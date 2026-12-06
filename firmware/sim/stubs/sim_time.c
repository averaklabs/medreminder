/* Simulator wall clock: the real clock plus an offset (sim_time.h) */
#include <pthread.h>
#include <sys/time.h>
#include <time.h>

#undef time /* this file reads the real clock */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static long s_offset; /* seconds */

time_t sim_time(time_t *t)
{
    pthread_mutex_lock(&s_lock);
    time_t now = time(NULL) + s_offset;
    pthread_mutex_unlock(&s_lock);
    if (t) {
        *t = now;
    }
    return now;
}

void sim_time_set(time_t at)
{
    pthread_mutex_lock(&s_lock);
    s_offset = (long)(at - time(NULL));
    pthread_mutex_unlock(&s_lock);
}

void sim_time_add(long seconds)
{
    pthread_mutex_lock(&s_lock);
    s_offset += seconds;
    pthread_mutex_unlock(&s_lock);
}
