#ifndef UMP_THREAD_UTIL_H_
#define UMP_THREAD_UTIL_H_

#include <pthread.h>

// See video/src/video/include/thread_util.h for the rationale of the global
// definition: ump call sites live inside namespace ecovacs::wt, while library
// headers and tests may live in the global namespace.
inline void SetThreadName(const char* name)
{
    (void) pthread_setname_np(pthread_self(), name);
}

// One using-declaration is enough: unlike ecovacs::video_common, there is no
// ecovacs::ump_common namespace to shadow ::ump_common, so qualified lookup
// from inside namespace ecovacs falls through to the global one.
namespace ump_common
{
    using ::SetThreadName;
}

#endif // UMP_THREAD_UTIL_H_
