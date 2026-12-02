#ifndef VIDEO_THREAD_UTIL_H_
#define VIDEO_THREAD_UTIL_H_

#include <pthread.h>

// Set the OS-level name of the calling thread (visible in `ps -T`,
// /proc/<pid>/task/<tid>/comm and gdb "info threads").
// Linux limits the name to 15 bytes + NUL; pthread_setname_np() rejects
// longer names with ERANGE.  Call at the top of the thread entry function.
//
// Defined in the global namespace: call sites live both inside and outside
// `namespace ecovacs`, so no single nested namespace is reachable from all
// of them.  The using-declarations below expose the two written spellings.
inline void SetThreadName(const char* name)
{
    (void) pthread_setname_np(pthread_self(), name);
}

namespace video_common
{
    using ::SetThreadName;
}

// ump defines ecovacs::video_common; without this, `video_common::SetThreadName`
// inside namespace ecovacs resolves to that namespace and never sees the
// global ::video_common above.
namespace ecovacs
{
namespace video_common
{
    using ::SetThreadName;
}
}

#endif // VIDEO_THREAD_UTIL_H_
