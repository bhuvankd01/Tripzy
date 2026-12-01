#ifndef RESERVATION_H
#define RESERVATION_H

/*
 * Bus Reservation Management System
 * ---------------------------------
 * Data Structures Used (all written by hand in C):
 *   1. Array (seats[40])          -> Tracks seat availability (0 = free, >0 = ticket ID).
 *   2. Singly Linked List         -> Stores confirmed passenger records.
 *   3. Linked-List Queue (FIFO)   -> Stores waiting list passengers when bus is full.
 */

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define EXPORT_FN EMSCRIPTEN_KEEPALIVE
#else
#define EXPORT_FN
#endif

/* Maximum number of seats in the bus */
#define MAX_SEATS 40

/* Fixed string buffer sizes for passenger fields */
#define NAME_LEN 64
#define PHONE_LEN 20
#define MSG_LEN 256
#define OUTPUT_BUF_LEN 16384

/* Return status codes for booking, cancellation, and queue operations */
typedef enum {
    RES_ERR_MEMORY = -5,
    RES_ERR_NOT_FOUND = -4,
    RES_ERR_SEAT_TAKEN = -3,
    RES_ERR_INVALID_INPUT = -2,
    RES_ERR_QUEUE_EMPTY = -1,
    RES_OK = 1,
    RES_WAITLISTED = 2,
    RES_CANCELLED_REASSIGNED = 3
} ReservationStatus;

/* Node for the Singly Linked List of confirmed passengers */
typedef struct PassengerNode {
    int ticket_id;
    char name[NAME_LEN];
    int age;
    char phone[PHONE_LEN];
    int seat_number; /* 1 to MAX_SEATS */
    struct PassengerNode *next;
} PassengerNode;

/* Node for the Linked-List Queue of waiting list passengers */
typedef struct WaitNode {
    char name[NAME_LEN];
    int age;
    char phone[PHONE_LEN];
    struct WaitNode *next;
} WaitNode;

/* FIFO Queue structure holding front and rear pointers */
typedef struct WaitingQueue {
    WaitNode *front;
    WaitNode *rear;
    int count;
} WaitingQueue;

/* Initialization and memory cleanup */
EXPORT_FN void init_system(void);
EXPORT_FN void free_all_memory(void);

/* Core reservation operations */
EXPORT_FN int book_seat(int seat_number, const char *name, int age, const char *phone);
EXPORT_FN int cancel_ticket(int ticket_id);

/* Search operations */
PassengerNode *search_by_ticket_id(int ticket_id);
EXPORT_FN const char *search_ticket_info(int ticket_id);

/* Waiting list queue operations (handwritten FIFO linked-list queue) */
EXPORT_FN int enqueue_waiting(const char *name, int age, const char *phone);
EXPORT_FN int dequeue_waiting(char *name_out, int *age_out, char *phone_out);

/* Display and listing functions (return formatted text in static C buffer) */
EXPORT_FN const char *list_available_seats(void);
EXPORT_FN const char *list_booked_seats(void);
EXPORT_FN const char *list_waiting_list(void);
EXPORT_FN const char *display_all_records(void);

/* Helper getters for UI / WebAssembly display */
EXPORT_FN int get_seat_ticket_id(int seat_number);
EXPORT_FN int get_booked_count(void);
EXPORT_FN int get_available_count(void);
EXPORT_FN int get_waiting_count(void);
EXPORT_FN const char *get_last_message(void);
EXPORT_FN const char *get_passengers_json(void);
EXPORT_FN const char *get_waiting_json(void);

#endif /* RESERVATION_H */
