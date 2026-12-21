/*
 * Unity Test File: queue_test_dequeue_cancellable.c
 *
 * Tests queue_dequeue_cancellable() from queue.c:
 *   - invalid arguments return NULL
 *   - a queued element is returned without waiting
 *   - a queued element is still returned when stop is already set
 *   - an empty queue waits until enqueue signals not_empty
 *   - an empty queue returns NULL after stop is set and queue_wake()
 *     broadcasts
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <pthread.h>
#include <time.h>

#include <src/queue/queue.h>

void test_queue_dequeue_cancellable_null_args(void);
void test_queue_dequeue_cancellable_ready_item(void);
void test_queue_dequeue_cancellable_drains_when_stopped(void);
void test_queue_dequeue_cancellable_wakes_on_enqueue(void);
void test_queue_dequeue_cancellable_returns_on_stop(void);

typedef struct CancellableWait {
    Queue* queue;
    volatile sig_atomic_t stop;
    char* data;
    size_t size;
    int priority;
} CancellableWait;

static void* cancellable_consumer(void* arg) {
    CancellableWait* w = (CancellableWait*)arg;
    w->data = queue_dequeue_cancellable(w->queue, &w->size, &w->priority,
                                       &w->stop);
    return NULL;
}

static void* enqueue_after_delay(void* arg) {
    CancellableWait* w = (CancellableWait*)arg;
    struct timespec delay = {0, 20000000};
    nanosleep(&delay, NULL);
    queue_enqueue(w->queue, "delayed", 7, 3);
    return NULL;
}

static void* stop_after_delay(void* arg) {
    CancellableWait* w = (CancellableWait*)arg;
    struct timespec delay = {0, 20000000};
    nanosleep(&delay, NULL);
    w->stop = 1;
    queue_wake(w->queue);
    return NULL;
}

static int join_for(pthread_t thread, int seconds) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += seconds;
    return pthread_timedjoin_np(thread, NULL, &ts);
}

void setUp(void) {
    queue_system_init();
}

void tearDown(void) {
}

void test_queue_dequeue_cancellable_null_args(void) {
    size_t size = 0;
    int priority = 0;
    QueueAttributes attrs = {0};
    Queue* queue = queue_create("dequeue_cancellable_null", &attrs);
    TEST_ASSERT_NOT_NULL(queue);

    TEST_ASSERT_NULL(queue_dequeue_cancellable(NULL, &size, &priority, NULL));
    TEST_ASSERT_NULL(queue_dequeue_cancellable(queue, NULL, &priority, NULL));
    TEST_ASSERT_NULL(queue_dequeue_cancellable(queue, &size, NULL, NULL));
    queue_wake(NULL);

    queue_destroy(queue);
}

void test_queue_dequeue_cancellable_ready_item(void) {
    QueueAttributes attrs = {0};
    Queue* queue = queue_create("dequeue_cancellable_ready", &attrs);
    TEST_ASSERT_NOT_NULL(queue);
    TEST_ASSERT_TRUE(queue_enqueue(queue, "ready", 5, 1));

    size_t size = 0;
    int priority = 0;
    char* data = queue_dequeue_cancellable(queue, &size, &priority, NULL);
    TEST_ASSERT_NOT_NULL(data);
    TEST_ASSERT_EQUAL_INT(5, size);
    TEST_ASSERT_EQUAL_INT(1, priority);
    TEST_ASSERT_EQUAL_STRING("ready", data);
    free(data);
    queue_destroy(queue);
}

void test_queue_dequeue_cancellable_drains_when_stopped(void) {
    QueueAttributes attrs = {0};
    Queue* queue = queue_create("dequeue_cancellable_drain", &attrs);
    TEST_ASSERT_NOT_NULL(queue);
    TEST_ASSERT_TRUE(queue_enqueue(queue, "kept", 4, 2));

    volatile sig_atomic_t stop = 1;
    size_t size = 0;
    int priority = 0;
    char* data = queue_dequeue_cancellable(queue, &size, &priority, &stop);
    TEST_ASSERT_NOT_NULL(data);
    TEST_ASSERT_EQUAL_STRING("kept", data);
    TEST_ASSERT_EQUAL_INT(4, size);
    TEST_ASSERT_EQUAL_INT(2, priority);
    free(data);
    queue_destroy(queue);
}

void test_queue_dequeue_cancellable_wakes_on_enqueue(void) {
    CancellableWait w = {0};
    QueueAttributes attrs = {0};
    w.queue = queue_create("dequeue_cancellable_enqueue", &attrs);
    TEST_ASSERT_NOT_NULL(w.queue);

    pthread_t consumer;
    pthread_t producer;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&consumer, NULL,
                                            cancellable_consumer, &w));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&producer, NULL,
                                            enqueue_after_delay, &w));

    TEST_ASSERT_EQUAL_INT(0, pthread_join(producer, NULL));
    int rc = join_for(consumer, 2);
    if (rc != 0) {
        w.stop = 1;
        queue_wake(w.queue);
        pthread_join(consumer, NULL);
    }

    TEST_ASSERT_EQUAL_INT(0, rc);
    TEST_ASSERT_NOT_NULL(w.data);
    TEST_ASSERT_EQUAL_INT(7, w.size);
    TEST_ASSERT_EQUAL_INT(3, w.priority);
    TEST_ASSERT_EQUAL_STRING("delayed", w.data);
    free(w.data);
    queue_destroy(w.queue);
}

void test_queue_dequeue_cancellable_returns_on_stop(void) {
    CancellableWait w = {0};
    QueueAttributes attrs = {0};
    w.queue = queue_create("dequeue_cancellable_stop", &attrs);
    TEST_ASSERT_NOT_NULL(w.queue);

    pthread_t consumer;
    pthread_t stopper;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&consumer, NULL,
                                            cancellable_consumer, &w));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&stopper, NULL,
                                            stop_after_delay, &w));

    TEST_ASSERT_EQUAL_INT(0, pthread_join(stopper, NULL));
    int rc = join_for(consumer, 2);
    if (rc != 0) {
        w.stop = 1;
        queue_wake(w.queue);
        pthread_join(consumer, NULL);
    }

    TEST_ASSERT_EQUAL_INT(0, rc);
    TEST_ASSERT_NULL(w.data);
    TEST_ASSERT_TRUE(w.stop != 0);
    queue_destroy(w.queue);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_queue_dequeue_cancellable_null_args);
    RUN_TEST(test_queue_dequeue_cancellable_ready_item);
    RUN_TEST(test_queue_dequeue_cancellable_drains_when_stopped);
    RUN_TEST(test_queue_dequeue_cancellable_wakes_on_enqueue);
    RUN_TEST(test_queue_dequeue_cancellable_returns_on_stop);
    return UNITY_END();
}
