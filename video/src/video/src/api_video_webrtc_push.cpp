#include "api_video_webrtc_push.h"
#include "thread_util.h"

#include <log.h>
#include "osp.h"

#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

// ringbuffer.h defines a `min`/`max` macro via GCC statement expressions that
// corrupts C++ STL headers.  Include it after all STL headers and immediately
// undefine the macros so later code (and <algorithm>) keeps working.
#include "ringbuffer.h"
#ifdef min
#  undef min
#endif
#ifdef max
#  undef max
#endif

namespace ecovacs
{
    // ---- Audio pipeline constants (mirror RTSP push) ----
    static constexpr int AUDIO_RING_BUFFER_SIZE = 8192;    // 8KB, power of 2 (~25 frames / 250ms @ 16kHz)
    static constexpr int AUDIO_INPUT_RATE = 16000;          // ALSA capture rate
    static constexpr int AUDIO_OUTPUT_RATE = 8000;          // G.711 output rate
    static constexpr int AUDIO_INPUT_CHANNELS = 1;          // capture mono
    static constexpr int AUDIO_FRAME_MS = 10;               // 10ms per G.711 frame

    static uint64_t NowUs() {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // Keyframe detection for Annex-B H264 (SPS=7 / IDR=5).
    static bool H264IsKeyframe(const uint8_t* data, size_t size) {
        size_t i = 0;
        while (i + 2 < size) {
            if (data[i] == 0 && data[i + 1] == 0) {
                size_t sl = 0;
                if (data[i + 2] == 1) sl = 3;
                else if (i + 3 < size && data[i + 2] == 0 && data[i + 3] == 1) sl = 4;
                if (sl) {
                    uint8_t t = data[i + sl] & 0x1F;
                    if (t == 5 || t == 7) return true;
                    i += sl + 1; continue;
                }
            }
            ++i;
        }
        return false;
    }

    VideoWebrtcPush::VideoWebrtcPush() = default;
    VideoWebrtcPush::~VideoWebrtcPush() { UnInit(); }

    std::unique_ptr<VideoWebrtcPush> VideoWebrtcPush::Create() {
        auto obj = std::unique_ptr<VideoWebrtcPush>(new VideoWebrtcPush());
        if (0 != obj->Init()) {
            ump_error("[webrtc] Failed to create VideoWebrtcPush\n");
            return nullptr;
        }
        return obj;
    }

    void VideoWebrtcPush::SetVideoEncode(std::shared_ptr<VideoEncode> encode) {
        video_encode_ = encode;
    }

    int32_t VideoWebrtcPush::Init() {
        if (IPC_INTELLI_SOK != IntelliBufCreate(&h264_buf_hndl_, kH264QueueSize)) {
            ump_error("[webrtc] IntelliBufCreate failed\n");
            return -1;
        }
        for (int i = 0; i < kH264QueueSize; ++i) {
            if (IPC_INTELLI_SOK != IntelliPutBuffer(&h264_buf_hndl_, &h264_buf_[i], IPC_INTELLI_EMPTY_BUFFER_FLAG)) {
                ump_error("[webrtc] IntelliPutBuffer failed for idx %d\n", i);
                IntelliBufDelete(&h264_buf_hndl_);
                return -1;
            }
        }
        return 0;
    }

    int32_t VideoWebrtcPush::UnInit() {
        StopPush();
        AudioUninit();
        if (h264_buf_hndl_.emptyQue.pu64Queue != nullptr) {
            IntelliBufDelete(&h264_buf_hndl_);
            h264_buf_hndl_ = {};
        }
        return 0;
    }

    int32_t VideoWebrtcPush::StartPush() {
        bool expected = false;
        if (!push_started_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            ump_info("[webrtc] push already running\n");
            return 0;
        }
        quit_.store(false, std::memory_order_release);

        // Create the SPSC ring buffer BEFORE transport_->Start(), because
        // Start() launches MixThread which calls OnAudioFrame() every 10ms
        // (even with no viewers, AudioMixer outputs silence frames).  A null
        // recv_audio_rb_ in OnAudioFrame would dereference nullptr and crash.
        recv_audio_rb_ = ringbuffer_create(kPcmRingBufferSize);
        if (!recv_audio_rb_) {
            ump_error("[webrtc-audio] failed to create PCM ring buffer\n");
            push_started_.store(false, std::memory_order_release);
            return -1;
        }

        WebrtcTransportConfig tcfg;
        tcfg.signaling_url = config_.signaling_url;
        tcfg.stun_url = config_.stun_url;
        tcfg.turn_url = config_.turn_url;
        tcfg.turn_username = config_.turn_username;
        tcfg.turn_password = config_.turn_password;
        tcfg.max_viewers = config_.max_viewers;
        if (video_encode_) {
            tcfg.video_width = (uint32_t)video_encode_->GetWidth();
            tcfg.video_height = (uint32_t)video_encode_->GetHeight();
            tcfg.video_fps = video_encode_->GetMaxFramerate();
        }

        transport_ = WebrtcTransport::Create();
        if (!transport_) {
            ump_error("[webrtc] WebrtcTransport::Create failed\n");
            ringbuffer_destroy(recv_audio_rb_);
            recv_audio_rb_ = nullptr;
            push_started_.store(false, std::memory_order_release);
            return -1;
        }
        transport_->Init(tcfg);
        transport_->SetVideoEncoder(this);
        transport_->SetViewerListener(this);
        // Receive-side: bind audio/video receivers for browser -> device media.
        transport_->SetAudioReceiver(this);
        transport_->SetVideoReceiver(this);
        if (transport_->Start() != 0) {
            ump_error("[webrtc] transport Start failed\n");
            transport_.reset();
            ringbuffer_destroy(recv_audio_rb_);
            recv_audio_rb_ = nullptr;
            push_started_.store(false, std::memory_order_release);
            return -1;
        }

        // Start in VIDEO-ONLY mode: do NOT call AudioStart() here so the
        // capture / AEC / G.711 pipeline stays idle (saves CPU).  The browser
        // still negotiates an audio m-line, but ExternalAudioEncoder emits
        // silence when its queue is empty, so the browser hears nothing.
        // Two-way audio is enabled on demand via StartAudioCall().

        // Drain thread: pull H264 frames from the queue and feed the transport.
        send_thread_ = std::thread([this] {
            video_common::SetThreadName("wt_h264_send");
            while (!quit_.load(std::memory_order_acquire)) {
                TH264Buffer* f = DequeueLatestFrame();
                if (f && f->h264_frame) {
                    transport_->SendVideoFrame(
                        f->h264_frame->data(), f->h264_frame->size(),
                        H264IsKeyframe(f->h264_frame->data(), f->h264_frame->size()));
                    f->h264_frame->RelRef();
                    f->h264_frame = nullptr;
                    IntelliPutBuffer(&h264_buf_hndl_, f, IPC_INTELLI_EMPTY_BUFFER_FLAG);
                } else {
                    usleep(1000);
                }
            }
        });

        // Receive-side audio thread: forwards mixed PCM to the audio module.
        // The ring buffer was created above (before transport_->Start()).
        recv_audio_thread_ = std::thread(&VideoWebrtcPush::RecvAudioThread, this);

        // Async audio-call control thread: serializes StartAudioCall/StopAudioCall
        // so the ump signaling thread never blocks on ALSA open/close.
        audio_ctrl_quit_.store(false, std::memory_order_release);
        audio_call_target_.store(false, std::memory_order_release);
        audio_ctrl_thread_ = std::thread(&VideoWebrtcPush::AudioCtrlThreadFunc, this);

        return 0;
    }

    int32_t VideoWebrtcPush::StopPush() {
        bool expected = true;
        if (!push_started_.compare_exchange_strong(expected, false, std::memory_order_acq_rel))
            return 0;
        quit_.store(true, std::memory_order_release);
        // Request the control thread to bring audio down, then ask it to
        // exit.  State is owned by the control thread; we don't flip
        // audio_call_enabled_ directly here.
        audio_call_target_.store(false, std::memory_order_release);
        audio_ctrl_quit_.store(true, std::memory_order_release);
        audio_ctrl_cv_.notify_all();
        if (audio_ctrl_thread_.joinable()) audio_ctrl_thread_.join();
        // The control thread's final StopAudioCall() already ran AudioStop();
        // keep a redundant call for safety (it is idempotent).
        AudioStop();
        if (send_thread_.joinable()) send_thread_.join();
        // RecvAudioThread checks quit_ every mg_mgr_poll() tick (≤10 ms), so
        // no explicit wakeup is needed.
        if (recv_audio_thread_.joinable()) recv_audio_thread_.join();
        if (transport_) { transport_->Stop(); transport_.reset(); }

        // Cleanup receive-side resources.  The mongoose connection (recv_audio_conn_)
        // and event manager are owned by RecvAudioThread and freed when it exits.
        // The PCM ring buffer is SPSC: its producer (ump's MixThread) was
        // stopped by transport_->Stop() above, and its consumer
        // (RecvAudioThread) has joined, so no thread is touching it now.
        if (recv_audio_rb_) {
            ringbuffer_destroy(recv_audio_rb_);
            recv_audio_rb_ = nullptr;
        }
        {
            std::lock_guard<std::mutex> vlk(recv_video_mu_);
            for (auto& [pid, f] : recv_video_files_) { if (f) fclose(f); }
            recv_video_files_.clear();
        }

        return 0;
    }

    int32_t VideoWebrtcPush::StartAudioCall() {
        // Video push must be running; otherwise there is no PeerConnection to
        // carry the audio (and OnAudioFrame / RecvAudioThread are not up).
        if (!push_started_.load(std::memory_order_acquire)) {
            ump_warn("[webrtc-audio] StartAudioCall ignored: push not started\n");
            return -1;
        }
        // Idempotent: if already in a call, do nothing.
        bool expected = false;
        if (!audio_call_enabled_.compare_exchange_strong(expected, true,
                std::memory_order_acq_rel)) {
            ump_info("[webrtc-audio] StartAudioCall: already in call\n");
            return 0;
        }

        // Uplink (device -> browser): start ALSA capture + AEC + G.711.
        // On failure, roll back the gate so we stay in video-only mode.
        // No per-attempt log here: the ctrl thread retries every 50 ms and
        // emits a throttled ump_warn (~once per second) as the user-visible
        // signal when AudioStart keeps failing.
        if (AudioStart() != 0) {
            audio_call_enabled_.store(false, std::memory_order_release);
            return -1;
        }
        // NOTE: do NOT ringbuffer_reset(recv_audio_rb_) here.  OnAudioFrame
        // may be writing concurrently (gate just opened) and RecvAudioThread
        // is reading — ringbuffer_reset requires exclusive access and would
        // race.  Stale frames are handled by DrainAudioQueueToLatest().
        ump_info("[webrtc-audio] two-way audio call started\n");
        return 0;
    }

    void VideoWebrtcPush::StopAudioCall() {
        // Idempotent: if not in a call, do nothing.
        if (!audio_call_enabled_.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        // Uplink: stop capture -> SendAudioFrame is no longer called ->
        // ExternalAudioEncoder emits silence -> browser hears nothing.
        AudioStop();
        // NOTE: do NOT ringbuffer_reset(recv_audio_rb_) here (same race as
        // above — OnAudioFrame may still be in-flight from the ump thread).
        ump_info("[webrtc-audio] two-way audio call stopped, back to video-only\n");
    }

    void VideoWebrtcPush::OnFrame(video_common::EncodedImageBuffer* img,
                                  const video_common::CodecSpecificInfo* info) {
        if (!img || !info) return;
        if (!push_started_.load(std::memory_order_acquire)) return;
        if (info->codecType != video_common::kVideoCodecH264) return;

        // Track average encoded frame size (EMA) of P-frames only so that
        // large IDR frames don't skew the estimate and over-penalize fps.
        if (info->codecSpecific.H264.idr_frame == false) {
            size_t cur = avg_frame_size_.load(std::memory_order_relaxed);
            size_t next = (cur == 0) ? img->size()
                                     : (cur * 9 + img->size()) / 10;
            avg_frame_size_.store(next, std::memory_order_relaxed);
        }

        EnqueueFrame(img, info);
    }

    void VideoWebrtcPush::EnqueueFrame(video_common::EncodedImageBuffer* img,
                                       const video_common::CodecSpecificInfo* info) {
        TH264Buffer* f = (TH264Buffer*)IntelliGetBuffer(&h264_buf_hndl_, IPC_INTELLI_EMPTY_BUFFER_FLAG, IPC_INTELLI_TIMEOUT_NONE);
        if (!f) {
            TH264Buffer* old = (TH264Buffer*)IntelliGetBuffer(&h264_buf_hndl_, IPC_INTELLI_FULL_BUFFER_FLAG, IPC_INTELLI_TIMEOUT_NONE);
            if (old) {
                if (old->h264_frame) old->h264_frame->RelRef();
                IntelliPutBuffer(&h264_buf_hndl_, old, IPC_INTELLI_EMPTY_BUFFER_FLAG);
            }
            f = (TH264Buffer*)IntelliGetBuffer(&h264_buf_hndl_, IPC_INTELLI_EMPTY_BUFFER_FLAG, IPC_INTELLI_TIMEOUT_NONE);
        }
        if (!f) { ump_error("[webrtc] queue full, drop frame\n"); return; }

        // Prefix SPS/PPS in front of an IDR.
        if ((img->data()[4] & 0x1F) == 5 && info->codecSpecific.H264.sps_pps_len > 0) {
            uint32_t h264_size = img->size();
            uint32_t sps_pps_size = info->codecSpecific.H264.sps_pps_len;
            uint8_t* data = (uint8_t*)malloc(h264_size + sps_pps_size);
            if (info->codecSpecific.H264.sps_pps)
                std::memcpy(data, info->codecSpecific.H264.sps_pps, sps_pps_size);
            std::memcpy(data + sps_pps_size, img->data(), h264_size);
            video_common::EncodedImageBuffer* adapter =
                new video_common::EncodedImageBuffer(data, h264_size + sps_pps_size);
            free(data);
            adapter->AddRef();
            f->h264_frame = adapter;
        } else {
            img->AddRef();
            f->h264_frame = img;
        }
        IntelliPutBuffer(&h264_buf_hndl_, f, IPC_INTELLI_FULL_BUFFER_FLAG);
    }

    VideoWebrtcPush::TH264Buffer* VideoWebrtcPush::DequeueLatestFrame() {
        return (TH264Buffer*)IntelliGetBuffer(&h264_buf_hndl_, IPC_INTELLI_FULL_BUFFER_FLAG, IPC_INTELLI_TIMEOUT_NONE);
    }

    void VideoWebrtcPush::OnRatesChanged(uint32_t bitrate_bps, uint32_t framerate_fps) {
        if (!video_encode_) return;
        // framerate_fps from libwebrtc is the observed source (black-frame)
        // rate, not a network-adaptive suggestion.  Derive a sustainable fps
        // from the target bitrate and the measured average encoded-frame size.
        uint32_t max_fps = video_encode_->GetMaxFramerate();
        if (max_fps == 0) max_fps = 25;
        uint32_t target_fps = max_fps;
        size_t avg_size = avg_frame_size_.load(std::memory_order_relaxed);
        if (avg_size > 0) {
            uint32_t calc = (uint32_t)(bitrate_bps / (avg_size * 8));
            target_fps = std::min(calc, max_fps);
            if (target_fps < 5) target_fps = 5; // floor, keep video playable
        }
        video_common::RateControlParameters p;
        p.target_bitrate = bitrate_bps;
        p.framerate_fps = target_fps;
        video_encode_->SetRates(p);
    }

    void VideoWebrtcPush::OnKeyFrameRequested() {
        if (!video_encode_) return;
        // The hardware H.264 encoder is shared by all viewers.  When several
        // viewers send PLI/FIR at the same time (e.g. after a shared network
        // blip) we must not hammer it with back-to-back IDR requests.  A
        // single IDR is broadcast to every viewer via SendVideoFrame, so one
        // request every 500ms is enough to let everyone recover.
        int64_t now_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        int64_t last = last_keyframe_req_us_.load(std::memory_order_relaxed);
        static constexpr int64_t kMinIntervalUs = 500 * 1000;
        if (now_us - last < kMinIntervalUs) return;
        if (!last_keyframe_req_us_.compare_exchange_strong(last, now_us,
                std::memory_order_relaxed)) return;
        ump_info("[webrtc] OnKeyFrameRequested -> hardware encoder\n");
        video_encode_->RequestKeyFrame();
    }

    void VideoWebrtcPush::OnViewerConnected(const std::string& peer_id) {
        ump_info("[webrtc] viewer (peer_id=%s) connected, requesting keyframe\n",
                 peer_id.c_str());
        // A new viewer needs a keyframe to start decoding.  Go through the
        // throttled OnKeyFrameRequested() entry so rapid viewer joins (and
        // PLI/FIR from existing viewers) share the same 500ms coalescing
        // window and cannot overwhelm the shared hardware encoder.
        this->OnKeyFrameRequested();
    }

    void VideoWebrtcPush::OnViewerDisconnected(const std::string& peer_id) {
        ump_info("[webrtc] viewer (peer_id=%s) disconnected\n", peer_id.c_str());
    }

    void VideoWebrtcPush::OnAudioCallStateChanged(bool enable) {
        // Runs on the ump signaling thread (inside HandleOffer).  Must NOT
        // block — the SDP answer has not been created yet.  Just record the
        // desired state and wake the dedicated control thread.
        ump_info("[webrtc-audio] aggregated audio call state -> %s (async)\n",
                 enable ? "ON" : "OFF");
        audio_call_target_.store(enable, std::memory_order_release);
        // notify_one does not require the mutex to be held; the control
        // thread's wait_for has a 100 ms timeout as a fallback against any
        // lost wakeup, so worst-case latency is 100 ms.
        audio_ctrl_cv_.notify_one();
    }

    void VideoWebrtcPush::AudioCtrlThreadFunc() {
        video_common::SetThreadName("wt_audio_ctrl");
        // Drive audio_call_enabled_ to match audio_call_target_.  We compare
        // the *desired* target against the *actually applied* enabled flag
        // (NOT a cached last_target), because the target may change while
        // AudioStart()/AudioStop() is running (ALSA open/close takes ~200ms).
        while (!audio_ctrl_quit_.load(std::memory_order_acquire)) {
            bool target  = audio_call_target_.load(std::memory_order_acquire);
            bool enabled = audio_call_enabled_.load(std::memory_order_acquire);

            if (target == enabled) {
                // State already matches: wait for a change or quit.
                std::unique_lock<std::mutex> lk(audio_ctrl_mu_);
                audio_ctrl_cv_.wait_for(lk, std::chrono::milliseconds(100), [this] {
                    return audio_ctrl_quit_.load(std::memory_order_acquire) ||
                           audio_call_target_.load(std::memory_order_acquire) !=
                               audio_call_enabled_.load(std::memory_order_acquire);
                });
            } else {
                // Apply the target state.  StartAudioCall/StopAudioCall are
                // idempotent and serialized by this single thread.
                int rc = 0;
                if (target) {
                    rc = StartAudioCall();
                } else {
                    StopAudioCall();
                }
                bool now_enabled = audio_call_enabled_.load(std::memory_order_acquire);
                if (audio_call_target_.load(std::memory_order_acquire) == now_enabled) {
                    // Applied successfully.
                    continue;
                }
                // Failed to apply (e.g. ALSA busy).  Retry with backoff.
                // We MUST NOT flip audio_call_target_ here: ump owns the
                // audio-call state and only ump may change the target.
                // Silently resetting target to false would desync us from
                // ump's audio_call_state_ (ump keeps reporting "in call"
                // while the device stays muted, with no recovery until the
                // next mode switch or an ICE flicker).  Keeping target ==
                // ump's intent means the next retry succeeds as soon as
                // ALSA becomes available again, fully self-healing.
                if (target) {
                    // Throttle the log: ~once per second.  A function-local
                    // static is sufficient — there is a single push instance
                    // and this counter has no effect on control logic.
                    static uint32_t fail_cnt = 0;
                    if (++fail_cnt % 20 == 1) {
                        ump_warn("[webrtc-audio] AudioStart failed %u times, retrying in 50ms\n",
                                 fail_cnt);
                    }
                }
                usleep(50000);  // 50 ms retry backoff
            }
        }
        // Final cleanup on exit: make sure audio is stopped.
        StopAudioCall();
    }

    // =====================================================================
    //  Audio pipeline (device -> browser)
    //  ALSA @16kHz mono -> ringbuffer -> resample 16k->8k -> G.711 A-law
    //  -> transport_->SendAudioFrame()
    // =====================================================================
    int32_t VideoWebrtcPush::AudioInit() {
        audio_ring_buf_ = ringbuffer_create(AUDIO_RING_BUFFER_SIZE);
        if (!audio_ring_buf_) {
            ump_error("[webrtc-audio] ringbuffer_create failed\n");
            return -1;
        }
        // AEC reference ringbuffer: holds the speaker-loopback channel
        // captured from ALSA (same frame as mic, hardware-aligned).
        audio_ref_buf_ = ringbuffer_create(AUDIO_RING_BUFFER_SIZE);
        if (!audio_ref_buf_) {
            ump_error("[webrtc-audio] ref ringbuffer_create failed\n");
            ringbuffer_destroy(audio_ring_buf_);
            audio_ring_buf_ = nullptr;
            return -1;
        }
        if (!audio_resampler_.Init(AUDIO_INPUT_CHANNELS, AUDIO_INPUT_RATE, AUDIO_OUTPUT_RATE)) {
            ump_error("[webrtc-audio] resampler init failed\n");
            ringbuffer_destroy(audio_ring_buf_);
            audio_ring_buf_ = nullptr;
            ringbuffer_destroy(audio_ref_buf_);
            audio_ref_buf_ = nullptr;
            return -1;
        }
        // 创建音频处理器（AEC + 降噪）。
        // - noise_level > 0: 开启降噪（1=Low ... 4=VeryHigh）
        // - aec_enabled_: 开启 AEC（即使 noise_level=0，AEC 仍工作）
        // audio_processor_create(sample_rate, noise_level<=0) = 纯 AEC 模式（关 AGC+NS）
        if (audio_processor_) {
            audio_processor_destroy(audio_processor_);
            audio_processor_ = nullptr;
        }
        if (aec_enabled_ || audio_noise_level_ != 0) {
            audio_processor_ = audio_processor_create(AUDIO_INPUT_RATE, audio_noise_level_);
            if (audio_processor_) {
                ump_info("[webrtc-audio] processor ready: aec=%s, noise_level=%d\n",
                         aec_enabled_ ? "on" : "off", audio_noise_level_);
            } else {
                ump_warn("[webrtc-audio] audio_processor_create failed (aec=%s, level=%d), running raw\n",
                         aec_enabled_ ? "on" : "off", audio_noise_level_);
            }
        } else {
            ump_info("[webrtc-audio] AEC and noise reduction both disabled\n");
        }
        ump_info("[webrtc-audio] init OK (in=%dHz ch=%d -> out=%dHz, aec=%s)\n",
                 AUDIO_INPUT_RATE, AUDIO_INPUT_CHANNELS, AUDIO_OUTPUT_RATE,
                 aec_enabled_ ? "on" : "off");
        return 0;
    }

    void VideoWebrtcPush::AudioUninit() {
        if (audio_ring_buf_) {
            ringbuffer_destroy(audio_ring_buf_);
            audio_ring_buf_ = nullptr;
        }
        if (audio_ref_buf_) {
            ringbuffer_destroy(audio_ref_buf_);
            audio_ref_buf_ = nullptr;
        }
        if (audio_processor_) {
            audio_processor_destroy(audio_processor_);
            audio_processor_ = nullptr;
        }
        audio_resampler_.Reset();
    }

    int32_t VideoWebrtcPush::AudioStart() {
        if (audio_running_.load(std::memory_order_acquire)) return 0;

        if (!audio_ring_buf_) {
            if (AudioInit() != 0) return -1;
        }

        audio_recorder_.RegisterCallback([this](const int16_t* data, size_t bytes,
                                                int sample_rate, int channels) {
            AudioCaptureCallback(data, bytes, sample_rate, channels);
        });

        if (!audio_recorder_.Init(audio_device_.c_str(), AUDIO_INPUT_RATE,
                                  audio_capture_channels_, AUDIO_FRAME_MS, 64)) {
            ump_error("[webrtc-audio] AlsaRecorder init failed: %s\n",
                      audio_recorder_.GetLastError().c_str());
            return -1;
        }
        if (!audio_recorder_.Start()) {
            ump_error("[webrtc-audio] AlsaRecorder start failed: %s\n",
                      audio_recorder_.GetLastError().c_str());
            audio_recorder_.CloseDevice();
            return -1;
        }

        audio_quit_.store(false, std::memory_order_release);
        audio_running_.store(true, std::memory_order_release);
        std::lock_guard<std::mutex> guard(audio_mutex_);
        audio_thread_ = std::thread([this] {
            video_common::SetThreadName("wt_cap_audio");
            while (AudioPushProcess()) {}
        });
        return 0;
    }

    void VideoWebrtcPush::AudioStop() {
        if (!audio_running_.load(std::memory_order_acquire)) return;
        audio_quit_.store(true, std::memory_order_release);
        audio_recorder_.Stop();
        {
            std::lock_guard<std::mutex> guard(audio_mutex_);
            if (audio_thread_.joinable()) audio_thread_.join();
        }
        audio_recorder_.CloseDevice();
        audio_running_.store(false, std::memory_order_release);
        if (audio_ring_buf_) ringbuffer_reset(audio_ring_buf_);
        if (audio_ref_buf_) ringbuffer_reset(audio_ref_buf_);
    }

    void VideoWebrtcPush::AudioCaptureCallback(const int16_t* data, size_t bytes,
                                               int sample_rate, int channels) {
        (void)sample_rate;
        if (!audio_ring_buf_ || !audio_running_.load(std::memory_order_acquire)) return;

        if (channels <= 0) return;
        size_t total_samples = bytes / sizeof(int16_t);
        size_t mono_samples = total_samples / channels;

        int16_t mic_buf[4096];  // 麦克风声道 10ms @16kHz = 160 samples
        int16_t ref_buf[4096];  // 参考声道 10ms @16kHz = 160 samples
        if (mono_samples > sizeof(mic_buf) / sizeof(int16_t)) return;

        // 声道边界校验：mic/ref index 必须在有效范围内
        int mic_ch = (channels > audio_mic_channel_) ? audio_mic_channel_ : 0;
        int ref_ch = (channels > audio_ref_channel_) ? audio_ref_channel_ : (channels - 1);

        if (channels == 1) {
            // 单声道兜底：整帧即 mic，参考为空（AEC 无效，等同透传）
            std::memcpy(mic_buf, data, mono_samples * sizeof(int16_t));
            if (audio_ref_buf_)
                ringbuffer_reset(audio_ref_buf_);
        } else {
            // 多声道：抽取指定 index 的 mic 与 ref 声道（同一份 data，天然对齐）
            for (size_t i = 0; i < mono_samples; ++i) {
                mic_buf[i] = data[i * channels + mic_ch];
                ref_buf[i] = data[i * channels + ref_ch];
            }
        }

        // 存 mic 到主 ringbuffer，ref 到参考 ringbuffer（扬声器回环，AEC 用）
        unsigned int mono_bytes = mono_samples * sizeof(int16_t);
        ringbuffer_put(audio_ring_buf_, (const char*)mic_buf, mono_bytes);
        if (channels > 1 && audio_ref_buf_) {
            ringbuffer_put(audio_ref_buf_, (const char*)ref_buf, mono_bytes);
        }
    }

    bool VideoWebrtcPush::AudioPushProcess() {
        if (audio_quit_.load(std::memory_order_acquire)) return false;
        // Uplink gate: if the call was stopped while the capture thread is
        // still winding down, drop frames instead of sending real audio.
        if (!audio_call_enabled_.load(std::memory_order_acquire)) return true;

        // 10ms @ 16kHz mono = 160 samples = 320 bytes
        const uint32_t frame_bytes = AUDIO_INPUT_RATE * AUDIO_FRAME_MS * 2 / 1000;

        if (!audio_ring_buf_) return true;

        unsigned int ring_len = ringbuffer_len(audio_ring_buf_);
        unsigned int ref_ring_len = audio_ref_buf_ ? ringbuffer_len(audio_ref_buf_) : 0;
        // AEC 开启时，mic 与 ref 必须同时足帧（保持严格对齐）；不足则等下一拍
        if (ring_len < frame_bytes || (aec_enabled_ && ref_ring_len < frame_bytes)) {
            usleep(1000);
            return true;
        }

        // 读 mic 帧
        std::vector<int16_t> pcm_in(frame_bytes / sizeof(int16_t));
        unsigned int got = ringbuffer_get(audio_ring_buf_, (char*)pcm_in.data(), frame_bytes);
        if (got < frame_bytes) return true;

        // AEC 开启时读对应 ref 帧
        std::vector<int16_t> pcm_ref;
        const int16_t* ref_ptr = nullptr;
        if (aec_enabled_ && audio_ref_buf_) {
            pcm_ref.assign(frame_bytes / sizeof(int16_t), 0);
            if (ringbuffer_get(audio_ref_buf_, (char*)pcm_ref.data(), frame_bytes) < frame_bytes) {
                return true;  // ref 不足，丢弃该帧保持对齐
            }
            ref_ptr = pcm_ref.data();
        }

        std::vector<int16_t> denoised;
        const int16_t* proc_src = pcm_in.data();
        if (audio_processor_) {
            denoised.resize(pcm_in.size());
            audio_processor_process(audio_processor_, pcm_in.data(), ref_ptr, denoised.data());
            proc_src = denoised.data();
        }

        // Resample 16kHz -> 8kHz
        std::vector<int16_t> pcm_out;
        size_t output_samples = audio_resampler_.Process(proc_src, pcm_in.size(), pcm_out);
        if (output_samples == 0) {
            ump_warn("[webrtc-audio] resample produced 0 samples\n");
            return true;
        }
        // G.711 A-law encode

        std::vector<uint8_t> g711_data = g711_encoder_.Encode(pcm_out.data(), output_samples);
        if (g711_data.empty()) {
            ump_warn("[webrtc-audio] g711 encode empty\n");
            return true;
        }
        // Fan-out to all connected viewers via the transport.

        if (transport_) transport_->SendAudioFrame(g711_data.data(), g711_data.size());

        return true;
    }

    // =====================================================================
    //  Receive-side (browser -> device)
    //  Audio: ump already mixed all viewers' PCM via AudioMixer; we enqueue
    //         it and RecvAudioThread() forwards it to the audio module over TCP.
    //  Video: save H.264 bitstream to per-peer file.
    // =====================================================================

    void VideoWebrtcPush::OnAudioFrame(const std::string& peer_id,
                                       const int16_t* pcm, size_t samples,
                                       int sample_rate, int channels) {
        if (!pcm || samples == 0) return;
        // Video-only mode: drop all received PCM so nothing is forwarded to
        // the audio module.  The gate is checked before the ring-buffer write
        // to avoid even touching the producer side.
        if (!audio_call_enabled_.load(std::memory_order_acquire)) return;
        // Guard: recv_audio_rb_ is created before transport_->Start() but a
        // defensive null check keeps this callback crash-free if the startup
        // ordering ever changes.
        if (!recv_audio_rb_) return;
        (void)peer_id;
        // The ring buffer uses a fixed frame size (480 samples @ 48kHz mono).
        // Warn (throttled) if the ump layer ever changes the format so the
        // mismatch is visible instead of silently mis-playing.
        if (sample_rate != 48000 || channels != 1 || samples != kPcmFrameSamples) {
            static std::atomic<uint32_t> warn_cnt{0};
            if (warn_cnt.fetch_add(1, std::memory_order_relaxed) % 500 == 0)
                ump_warn("[webrtc-audio] unexpected PCM format peer=%s rate=%d ch=%d samples=%zu (expected 48000/1/480)\n",
                         peer_id.c_str(), sample_rate, channels, samples);
            return;  // skip frames that don't match the fixed ring-buffer slot
        }
        // The ump layer already mixed all viewers' audio via AudioMixer.
        // Write the mixed PCM into the SPSC lock-free ring buffer; the actual
        // TCP send to the audio module happens in RecvAudioThread().  This
        // callback (invoked from ump's MixThread every 10ms) never blocks:
        // ringbuffer_put only touches write_pos (the producer's exclusive
        // field).  When the buffer is full we drop the NEWEST frame — this is
        // the only safe choice for the producer, since ringbuffer_get writes
        // read_pos (the consumer's exclusive field) and doing that here would
        // violate the SPSC single-writer invariant.  The 4 KB buffer caps the
        // resulting lag at ~40 ms, and the consumer clears any backlog as soon
        // as it recovers, so the lag is self-healing.
        if (ringbuffer_space_left(recv_audio_rb_) >= kPcmFrameBytes)
            ringbuffer_put(recv_audio_rb_, reinterpret_cast<const char*>(pcm),
                           kPcmFrameBytes);
    }

    void VideoWebrtcPush::RecvAudioThread() {
        video_common::SetThreadName("wt_recv_audio");
        using clock = std::chrono::steady_clock;
        // Initialize the mongoose event manager.  All mg_* calls for the
        // audio-module connection happen in this thread (mongoose is single-
        // threaded; the PCM queue is the only cross-thread boundary).
        mg_mgr_init(&recv_audio_mgr_, this);

        while (!quit_.load(std::memory_order_acquire)) {
            auto now = clock::now();

            // (Re)connect to the audio module when disconnected and the
            // backoff period has elapsed.
            if (recv_audio_state_ == AudioConnState::kDisconnected) {
                if (now >= recv_audio_next_reconnect_) {
                    char addr[64];
                    snprintf(addr, sizeof(addr), "tcp://%s:%d",
                             kAudioModuleHost, kAudioModulePort);
                    recv_audio_conn_ = mg_connect(&recv_audio_mgr_, addr,
                                                  AudioModuleMgHandler);
                    if (recv_audio_conn_) {
                        recv_audio_conn_->user_data = this;
                        recv_audio_state_ = AudioConnState::kConnecting;
                        recv_audio_state_since_ = now;
                    } else {
                        recv_audio_next_reconnect_ = now +
                            std::chrono::milliseconds(kReconnectBackoffMs);
                    }
                }
            }

            // Connect timeout: abandon the attempt if MG_EV_CONNECT never
            // arrives (e.g. listen backlog full).  Force-close so the state
            // machine resets via MG_EV_CLOSE.  Reset the timestamp so we
            // don't log repeatedly while waiting for CLOSE.
            if (recv_audio_state_ == AudioConnState::kConnecting &&
                now - recv_audio_state_since_ >
                    std::chrono::milliseconds(kAudioLinkTimeoutMs)) {
                ump_warn("[webrtc-audio] connect to audio module timed out\n");
                if (recv_audio_conn_)
                    recv_audio_conn_->flags |= MG_F_CLOSE_IMMEDIATELY;
                recv_audio_state_since_ = clock::time_point::max();
            }

            // Drive the mongoose event loop.  A 10 ms poll interval keeps
            // latency low (PCM frames arrive every 10 ms) without burning CPU.
            mg_mgr_poll(&recv_audio_mgr_, 10);
        }

        // Shutdown: close any active connection and free the manager.
        if (recv_audio_conn_) {
            recv_audio_conn_->flags |= MG_F_CLOSE_IMMEDIATELY;
            recv_audio_conn_ = nullptr;
        }
        mg_mgr_free(&recv_audio_mgr_);
    }

    void VideoWebrtcPush::AudioModuleMgHandler(struct mg_connection* nc, int ev,
                                               void* ev_data) {
        // mg_mgr_init(&mgr_, this) stores this in mgr->user_data; use it as a
        // fallback in case nc->user_data is not yet set (e.g. early CLOSE).
        void* ud = nc->user_data ? nc->user_data : nc->mgr->user_data;
        if (!ud) return;
        static_cast<VideoWebrtcPush*>(ud)->AudioModuleEvHandler(nc, ev, ev_data);
    }

    void VideoWebrtcPush::AudioModuleEvHandler(struct mg_connection* nc, int ev,
                                               void* ev_data) {
        using clock = std::chrono::steady_clock;
        // Ignore events from any connection other than the one we currently
        // track.  A stale event from an old connection must never perturb the
        // state of a new one (the CLOSE handler clears recv_audio_conn_).
        if (nc != recv_audio_conn_) return;

        switch (ev) {
        case MG_EV_CONNECT: {
            // ev_data points to an int with the connect() result (0 = success).
            int* err = static_cast<int*>(ev_data);
            if (err && *err != 0) {
                ump_warn("[webrtc-audio] connect to audio module failed: %d\n", *err);
                // MG_EV_CLOSE will follow and reset state + backoff; don't
                // duplicate the bookkeeping here.
                return;
            }
            // Connected: send the format header and wait for the ack.
            mg_send(nc, kAudioModuleHeader, strlen(kAudioModuleHeader));
            recv_audio_state_ = AudioConnState::kHandshake;
            recv_audio_state_since_ = clock::now();
            break;
        }
        case MG_EV_RECV: {
            // Only interpret data while waiting for the handshake ack.
            // After that the audio module never sends anything back; drop
            // stray bytes so recv_mbuf cannot grow without bound.
            if (recv_audio_state_ != AudioConnState::kHandshake) {
                mbuf_remove(&nc->recv_mbuf, nc->recv_mbuf.len);
                break;
            }
            // Wait for a complete JSON object (closing '}') before deciding.
            // A partial {"ret":"ok" must NOT be treated as success, otherwise
            // the trailing bytes leak into recv_mbuf forever.
            std::string s(nc->recv_mbuf.buf, nc->recv_mbuf.len);
            auto close_pos = s.find('}');
            if (close_pos == std::string::npos) break;  // incomplete, wait more
            if (s.find("\"ret\":\"ok\"") != std::string::npos) {
                ump_info("[webrtc-audio] audio module connected, ack ok\n");
                recv_audio_state_ = AudioConnState::kReady;
                recv_audio_state_since_ = {};  // no pending send yet
            } else {
                ump_warn("[webrtc-audio] audio module ack unexpected: %s\n", s.c_str());
                nc->flags |= MG_F_CLOSE_IMMEDIATELY;
            }
            mbuf_remove(&nc->recv_mbuf, close_pos + 1);
            break;
        }
        case MG_EV_SEND: {
            // mongoose emits MG_EV_SEND after ANY partial write (n != 0),
            // not only when the buffer drains.  Only a fully drained send
            // buffer means the peer is keeping up; a slow peer consuming a
            // few bytes per tick would otherwise reset the stall timer
            // forever and never trigger reconnection.
            // Only touch the stall timer in kReady: in kHandshake the same
            // field holds the handshake-start timestamp and must not be
            // cleared by the header's send completing.
            if (recv_audio_state_ == AudioConnState::kReady &&
                nc->send_mbuf.len == 0)
                recv_audio_state_since_ = {};
            break;
        }
        case MG_EV_POLL: {
            if (recv_audio_state_ == AudioConnState::kHandshake) {
                // Handshake timeout: the audio module never acked the header.
                if (clock::now() - recv_audio_state_since_ >
                    std::chrono::milliseconds(kAudioLinkTimeoutMs)) {
                    ump_warn("[webrtc-audio] audio module handshake timed out\n");
                    nc->flags |= MG_F_CLOSE_IMMEDIATELY;
                    // mg_close_conn() runs on a later poll; suppress repeat
                    // warnings until MG_EV_CLOSE resets the timestamp.
                    recv_audio_state_since_ = clock::time_point::max();
                }
                break;
            }
            if (recv_audio_state_ == AudioConnState::kReady) {
                // Send-stall detection: measure how long send_mbuf stays
                // NON-EMPTY.  A partial write is not progress; only a fully
                // drained buffer clears the timer (also in MG_EV_SEND).
                if (nc->send_mbuf.len > 0) {
                    if (recv_audio_state_since_ == clock::time_point{})
                        recv_audio_state_since_ = clock::now();
                    else if (clock::now() - recv_audio_state_since_ >
                             std::chrono::milliseconds(kAudioLinkTimeoutMs)) {
                        ump_warn("[webrtc-audio] audio module send stalled > %dms, reconnecting\n",
                                 kAudioLinkTimeoutMs);
                        nc->flags |= MG_F_CLOSE_IMMEDIATELY;
                        break;
                    }
                } else {
                    recv_audio_state_since_ = {};
                }
                DrainAudioQueueToMongoose(nc);
            }
            break;
        }
        case MG_EV_CLOSE: {
            recv_audio_state_ = AudioConnState::kDisconnected;
            recv_audio_conn_ = nullptr;
            recv_audio_state_since_ = {};
            recv_audio_next_reconnect_ = clock::now() +
                std::chrono::milliseconds(kReconnectBackoffMs);
            // After a disconnect, drop stale frames so we don't dump a burst
            // of old PCM when the link comes back.
            DrainAudioQueueToLatest();
            break;
        }
        default:
            break;
        }
    }

    void VideoWebrtcPush::DrainAudioQueueToMongoose(struct mg_connection* nc) {
        // Backpressure: if mongoose's send buffer already has too much unsent
        // data, skip this tick.  This prevents unbounded memory growth when
        // the audio module is slow to recv.  The send-stall timer in
        // AudioModuleEvHandler will close the link if this persists.
        if (nc->send_mbuf.len >= kSendMbufHighWater) return;

        // Drain available frames up to the high-water mark of the send buffer.
        // ringbuffer is SPSC lock-free; no mutex needed here.
        char frame_buf[kPcmFrameBytes];
        while (nc->send_mbuf.len < kSendMbufHighWater) {
            if (ringbuffer_len(recv_audio_rb_) < kPcmFrameBytes) break;
            // Check the return value: a short read means the frame was
            // partially consumed (shouldn't happen for SPSC, but guard
            // against sending uninitialized stack bytes as PCM noise).
            if (ringbuffer_get(recv_audio_rb_, frame_buf, kPcmFrameBytes)
                != kPcmFrameBytes)
                break;
            mg_send(nc, frame_buf, kPcmFrameBytes);
        }
    }

    void VideoWebrtcPush::DrainAudioQueueToLatest() {
        // Keep only the latest frame: discard everything except the last
        // kPcmFrameBytes so we don't dump a burst of stale PCM on reconnect.
        unsigned int len = ringbuffer_len(recv_audio_rb_);
        if (len <= kPcmFrameBytes) return;
        unsigned int to_discard = len - kPcmFrameBytes;
        char discard[1024];
        while (to_discard > 0) {
            unsigned int chunk = to_discard < sizeof(discard)
                                     ? to_discard
                                     : (unsigned int)sizeof(discard);
            unsigned int got = ringbuffer_get(recv_audio_rb_, discard, chunk);
            if (got == 0) break;  // defensive: len said there was data
            to_discard -= got;
        }
    }

    void VideoWebrtcPush::VideoRecvSaveFrame(const std::string& peer_id,
                                             const uint8_t* data, size_t size,
                                             bool keyframe) {
        std::lock_guard<std::mutex> lk(recv_video_mu_);
        FILE*& f = recv_video_files_[peer_id];
        if (!f) {
            std::string path = std::string("/tmp/webrtc_recv_") + peer_id + ".h264";
            f = fopen(path.c_str(), "wb");
            if (f) ump_info("[webrtc-recv] video save -> %s\n", path.c_str());
        }
        if (f) {
            fwrite(data, 1, size, f);
            fflush(f);
        }
    }

    void VideoWebrtcPush::OnVideoEncodedFrame(const std::string& peer_id,
                                              const uint8_t* h264_data, size_t size,
                                              bool is_keyframe, int64_t /*timestamp_us*/) {
        if (!h264_data || size == 0) return;
        VideoRecvSaveFrame(peer_id, h264_data, size, is_keyframe);
    }

} // namespace ecovacs
