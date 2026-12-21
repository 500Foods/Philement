/*
 * Thread-safe priority queue system for message passing.
 * 
  */

#ifndef QUEUE_H
#define QUEUE_H

#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <time.h>

/*
 * Queue System Constants
 * 
 * QUEUE_HASH_SIZE: 256 chosen because:
 * - Power of 2 for efficient modulo
 * - Balances memory use vs collision rate
 * - Sufficient for typical printer needs
 * - Small enough for embedded systems
 */
#define QUEUE_HASH_SIZE 256

/*
 * Queue Element Structure
 * 
 * Why this design?
 * - Separate data/size for variable messages
 * - Priority field enables urgent handling
 * - Timestamp enables age-based policies
 * - Next pointer supports efficient linking
 * 
 * Memory Layout:
 * - Aligned for efficient access
 * - Minimized padding waste
 * - Cache-friendly ordering
 */
typedef struct QueueElement {
    char* data;                     // Message data buffer
    size_t size;                    // Size of data in bytes
    int priority;                   // Message priority (higher = more urgent)
    struct timespec timestamp;      // Message creation time
    struct QueueElement* next;      // Next element in queue
} QueueElement;

/*
 * Queue Configuration
 *
 */
typedef struct QueueAttributes {
    size_t initial_memory;  // Initial memory allocation
    size_t chunk_size;      // Memory allocation granularity
    size_t warning_limit;   // Memory usage warning threshold
} QueueAttributes;

/*
 * Queue Structure
 *
 */
typedef struct Queue {
    char* name;                                     // Queue identifier
    QueueElement* head;                             // First element in queue
    QueueElement* tail;                             // Last element in queue
    size_t size;                                    // Number of elements
    size_t memory_used;                             // Total memory usage
    pthread_mutex_t mutex;                          // Queue lock
    pthread_cond_t not_empty;                       // Signaled when queue becomes non-empty
    pthread_cond_t not_full;                        // Signaled when queue has space
    struct Queue* hash_next;                        // Next queue in hash chain
    int highest_priority;                           // Highest current priority
    struct timespec oldest_element_timestamp;       // Oldest message time
    struct timespec youngest_element_timestamp;     // Newest message time
    QueueAttributes attrs;                          // Queue configuration attributes
    int refcount;                                   // Reference count for safe concurrent access
    bool pending_destroy;                           // Marked for destruction when refcount reaches 0
} Queue;

/*
 * Queue System State
 * 
 * Why this structure?
 * - Fixed-size array bounds memory use
 * - Single mutex for system operations
 * - Simple iteration for cleanup
 * - Efficient queue lookup
 */
typedef struct QueueSystem {
    Queue* queues[QUEUE_HASH_SIZE];  // Hash table of queues
    pthread_mutex_t mutex;           // System-wide lock
} QueueSystem;

extern QueueSystem queue_system;
extern int queue_system_initialized;  // Flag indicating if queue system is ready

/*
 * Queue System Interface
 *
 */

// Hash Function
unsigned int queue_hash(const char* str);  // DJB2 hash function for queue name lookup

// System Lifecycle
void queue_system_init(void);    // Initialize queue system
void queue_system_destroy(void); // Clean shutdown of all queues

// Queue Management
Queue* queue_find(const char* name);  // O(1) queue lookup (increments refcount)
Queue* queue_find_with_label(const char* name, const char* subsystem);  // O(1) queue lookup with custom subsystem (increments refcount)
Queue* queue_create(const char* name, const QueueAttributes* attrs);  // Create/get queue
Queue* queue_create_with_label(const char* name, const QueueAttributes* attrs, const char* subsystem);  // Create/get queue with custom subsystem
void queue_destroy(Queue* queue);  // Clean up queue resources (removes from hash, defers free if refs held)
bool queue_destroy_safe(Queue* queue);  // Idempotent destroy - safe to call multiple times, returns true if destroyed
void queue_release(Queue* queue);  // Release a reference obtained via queue_find

// Message Operations
bool queue_enqueue(Queue* queue, const char* data, size_t size, int priority);  // Add message
char* queue_dequeue(Queue* queue, size_t* size, int* priority);  // Remove message (blocks if empty)
/*
 * Block until a message is available, or until *stop is non-zero and
 * the queue is empty. A NULL stop never cancels (same wait as
 * queue_dequeue). A non-empty queue is still dequeued when *stop is
 * set, so a shutdown can drain. After storing a non-zero *stop, call
 * queue_wake() or the waiter stays asleep.
 */
char* queue_dequeue_cancellable(Queue* queue, size_t* size, int* priority,
                                const volatile sig_atomic_t* stop);
char* queue_dequeue_nonblocking(Queue* queue, size_t* size, int* priority);  // Remove message (returns NULL if empty)
/* Wake every thread blocked in queue_dequeue or queue_dequeue_cancellable. */
void queue_wake(Queue* queue);

// Reference counting for safe concurrent access
void queue_acquire(Queue* queue);  // Increment refcount (call when borrowing a queue pointer)
void queue_release(Queue* queue);  // Decrement refcount, destroy if reaches 0

// Monitoring
size_t queue_size(Queue* queue);  // Current message count
size_t queue_memory_usage(Queue* queue);  // Current memory use
long queue_oldest_element_age(Queue* queue);  // Oldest message age
long queue_youngest_element_age(Queue* queue);  // Newest message age

// Maintenance
void queue_clear(Queue* queue);  // Remove all messages

#endif // QUEUE_H
