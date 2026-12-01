#include "reservation.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Global Data Structures
 * ------------------------------------------------------------------------- */

/* 1. Array for 40 seats: 0 means available; > 0 stores the booked ticket_id */
static int seats[MAX_SEATS];

/* 2. Head pointer for the singly linked list of confirmed passengers */
static PassengerNode *passenger_head = NULL;

/* 3. Linked-list FIFO queue for passengers on the waiting list */
static WaitingQueue waiting_queue = {NULL, NULL, 0};

/* Counters and ticket ID generator */
static int booked_count = 0;
static int next_ticket_id = 1001;

/* Buffers used to pass status messages and formatted reports to UI / WASM */
static char last_message[MSG_LEN] = "System ready.";
static char output_buffer[OUTPUT_BUF_LEN];

/* -------------------------------------------------------------------------
 * Internal Helper Functions
 * ------------------------------------------------------------------------- */

/* Safely sets the last status message */
static void set_message(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(last_message, sizeof(last_message), fmt, args);
    va_end(args);
}

/* Safely appends formatted text to output_buffer without overflowing */
static void append_output(int *offset, const char *fmt, ...) {
    va_list args;
    int remaining;
    int written;

    if (*offset >= OUTPUT_BUF_LEN - 1) {
        return;
    }

    remaining = OUTPUT_BUF_LEN - *offset;
    va_start(args, fmt);
    written = vsnprintf(output_buffer + *offset, (size_t)remaining, fmt, args);
    va_end(args);

    if (written < 0) {
        return;
    }
    if (written >= remaining) {
        *offset = OUTPUT_BUF_LEN - 1;
    } else {
        *offset += written;
    }
}

/* Trims leading/trailing spaces and validates a passenger name */
static int validate_and_copy_name(const char *raw, char *dest, int max_len) {
    size_t start = 0;
    size_t len;
    size_t i;

    if (raw == NULL || dest == NULL || max_len < 2) {
        return 0;
    }

    /* Skip leading whitespace */
    while (raw[start] != '\0' && isspace((unsigned char)raw[start])) {
        start++;
    }

    len = strlen(raw + start);
    /* Remove trailing whitespace */
    while (len > 0 && isspace((unsigned char)raw[start + len - 1])) {
        len--;
    }

    if (len == 0 || len >= (size_t)max_len) {
        return 0;
    }

    /* Reject control characters */
    for (i = 0; i < len; i++) {
        if ((unsigned char)raw[start + i] < 32) {
            return 0;
        }
    }

    memcpy(dest, raw + start, len);
    dest[len] = '\0';
    return 1;
}

/* Validates age (must be between 1 and 120) */
static int validate_age(int age) {
    return (age >= 1 && age <= 120);
}

/* Trims whitespace and validates phone number (7 to 15 digits only) */
static int validate_and_copy_phone(const char *raw, char *dest, int max_len) {
    size_t start = 0;
    size_t len;
    size_t i;

    if (raw == NULL || dest == NULL || max_len < 16) {
        return 0;
    }

    while (raw[start] != '\0' && isspace((unsigned char)raw[start])) {
        start++;
    }

    len = strlen(raw + start);
    while (len > 0 && isspace((unsigned char)raw[start + len - 1])) {
        len--;
    }

    if (len < 7 || len > 15 || len >= (size_t)max_len) {
        return 0;
    }

    for (i = 0; i < len; i++) {
        if (!isdigit((unsigned char)raw[start + i])) {
            return 0;
        }
    }

    memcpy(dest, raw + start, len);
    dest[len] = '\0';
    return 1;
}

/* Allocates and initializes a new PassengerNode, then appends it to the list */
static PassengerNode *create_and_append_passenger(int seat_number,
                                                const char *name,
                                                int age,
                                                const char *phone) {
    PassengerNode *node = (PassengerNode *)malloc(sizeof(PassengerNode));
    if (node == NULL) {
        return NULL;
    }

    node->ticket_id = next_ticket_id++;
    snprintf(node->name, sizeof(node->name), "%s", name);
    node->age = age;
    snprintf(node->phone, sizeof(node->phone), "%s", phone);
    node->seat_number = seat_number;
    node->next = NULL;

    /* Insert at the end of the singly linked list to preserve booking order */
    if (passenger_head == NULL) {
        passenger_head = node;
    } else {
        PassengerNode *curr = passenger_head;
        while (curr->next != NULL) {
            curr = curr->next;
        }
        curr->next = node;
    }

    /* Mark the seat in the 40-seat array with this passenger's ticket ID */
    seats[seat_number - 1] = node->ticket_id;
    booked_count++;

    return node;
}

/* -------------------------------------------------------------------------
 * Initialization and Memory Management
 * ------------------------------------------------------------------------- */

/* Resets the reservation system and frees any previously allocated nodes */
EXPORT_FN void init_system(void) {
    int i;
    free_all_memory();
    for (i = 0; i < MAX_SEATS; i++) {
        seats[i] = 0;
    }
    booked_count = 0;
    next_ticket_id = 1001;
    set_message("Bus reservation system initialized (40 seats available).");
}

/* Frees every node in the passenger linked list and the waiting list queue */
EXPORT_FN void free_all_memory(void) {
    PassengerNode *p_curr = passenger_head;
    WaitNode *w_curr = waiting_queue.front;
    int i;

    while (p_curr != NULL) {
        PassengerNode *temp = p_curr;
        p_curr = p_curr->next;
        free(temp);
    }
    passenger_head = NULL;

    while (w_curr != NULL) {
        WaitNode *temp = w_curr;
        w_curr = w_curr->next;
        free(temp);
    }
    waiting_queue.front = NULL;
    waiting_queue.rear = NULL;
    waiting_queue.count = 0;

    for (i = 0; i < MAX_SEATS; i++) {
        seats[i] = 0;
    }
    booked_count = 0;
    set_message("All allocated memory freed.");
}

/* -------------------------------------------------------------------------
 * Waiting List Queue Operations (Handwritten Linked-List FIFO Queue)
 * ------------------------------------------------------------------------- */

/* Adds a passenger to the rear of the waiting list queue (only when bus is full) */
EXPORT_FN int enqueue_waiting(const char *name, int age, const char *phone) {
    char clean_name[NAME_LEN];
    char clean_phone[PHONE_LEN];
    WaitNode *node;

    if (booked_count < MAX_SEATS) {
        set_message("Seats are still available (%d free). Waiting list is only for a full bus.",
                    MAX_SEATS - booked_count);
        return RES_ERR_INVALID_INPUT;
    }

    if (!validate_and_copy_name(name, clean_name, sizeof(clean_name))) {
        set_message("Invalid name. Name cannot be empty or too long.");
        return RES_ERR_INVALID_INPUT;
    }
    if (!validate_age(age)) {
        set_message("Invalid age. Age must be between 1 and 120.");
        return RES_ERR_INVALID_INPUT;
    }
    if (!validate_and_copy_phone(phone, clean_phone, sizeof(clean_phone))) {
        set_message("Invalid phone number. Enter 7 to 15 digits.");
        return RES_ERR_INVALID_INPUT;
    }

    node = (WaitNode *)malloc(sizeof(WaitNode));
    if (node == NULL) {
        set_message("Memory allocation failed while adding to waiting list.");
        return RES_ERR_MEMORY;
    }

    snprintf(node->name, sizeof(node->name), "%s", clean_name);
    node->age = age;
    snprintf(node->phone, sizeof(node->phone), "%s", clean_phone);
    node->next = NULL;

    /* Enqueue at the rear of the linked-list queue */
    if (waiting_queue.rear == NULL) {
        waiting_queue.front = node;
        waiting_queue.rear = node;
    } else {
        waiting_queue.rear->next = node;
        waiting_queue.rear = node;
    }
    waiting_queue.count++;

    set_message("Bus is full. %s added to waiting list at position %d.",
                node->name, waiting_queue.count);
    return RES_WAITLISTED;
}

/* Removes and returns the passenger at the front of the waiting list queue */
EXPORT_FN int dequeue_waiting(char *name_out, int *age_out, char *phone_out) {
    WaitNode *front_node;

    if (waiting_queue.front == NULL) {
        set_message("Waiting list is empty.");
        return RES_ERR_QUEUE_EMPTY;
    }

    front_node = waiting_queue.front;

    if (name_out != NULL) {
        snprintf(name_out, NAME_LEN, "%s", front_node->name);
    }
    if (age_out != NULL) {
        *age_out = front_node->age;
    }
    if (phone_out != NULL) {
        snprintf(phone_out, PHONE_LEN, "%s", front_node->phone);
    }

    waiting_queue.front = front_node->next;
    if (waiting_queue.front == NULL) {
        waiting_queue.rear = NULL;
    }
    waiting_queue.count--;

    set_message("Dequeued from waiting list: %s (Age: %d, Phone: %s).",
                front_node->name, front_node->age, front_node->phone);
    free(front_node);
    return RES_OK;
}

/* -------------------------------------------------------------------------
 * Booking & Cancellation Operations
 * ------------------------------------------------------------------------- */

/*
 * Books a seat (1..40) for a passenger.
 * - Rejects invalid inputs.
 * - Adds to the waiting list ONLY when all 40 seats are already booked.
 * - Prevents duplicate booking when the bus still has free seats.
 */
EXPORT_FN int book_seat(int seat_number, const char *name, int age, const char *phone) {
    char clean_name[NAME_LEN];
    char clean_phone[PHONE_LEN];
    PassengerNode *new_passenger;

    if (!validate_and_copy_name(name, clean_name, sizeof(clean_name))) {
        set_message("Invalid name. Please enter a non-empty name (max 63 chars).");
        return RES_ERR_INVALID_INPUT;
    }
    if (!validate_age(age)) {
        set_message("Invalid age. Age must be between 1 and 120.");
        return RES_ERR_INVALID_INPUT;
    }
    if (!validate_and_copy_phone(phone, clean_phone, sizeof(clean_phone))) {
        set_message("Invalid phone number. Enter 7 to 15 digits only.");
        return RES_ERR_INVALID_INPUT;
    }

    /* Validate seat number bounds (allow 0 only as waitlist shortcut when full) */
    if (booked_count < MAX_SEATS) {
        if (seat_number < 1 || seat_number > MAX_SEATS) {
            set_message("Invalid seat number. Choose a seat between 1 and %d.", MAX_SEATS);
            return RES_ERR_INVALID_INPUT;
        }

        /* Prevent duplicate seat booking */
        if (seats[seat_number - 1] != 0) {
            set_message("Seat %d is already booked (Ticket #%d). Please pick an available seat.",
                        seat_number, seats[seat_number - 1]);
            return RES_ERR_SEAT_TAKEN;
        }

        new_passenger = create_and_append_passenger(seat_number, clean_name, age, clean_phone);
        if (new_passenger == NULL) {
            set_message("Memory allocation failed while booking seat.");
            return RES_ERR_MEMORY;
        }

        set_message("Booking confirmed! Ticket ID: %d | Seat: %d | Passenger: %s",
                    new_passenger->ticket_id, new_passenger->seat_number, new_passenger->name);
        return RES_OK;
    }

    /* Bus is full (all 40 seats are booked): reject invalid negative or >40 seats */
    if (seat_number < 0 || seat_number > MAX_SEATS) {
        set_message("Invalid seat number. Seat must be between 1 and %d.", MAX_SEATS);
        return RES_ERR_INVALID_INPUT;
    }

    /* Add to waiting list only when the bus is full */
    return enqueue_waiting(clean_name, age, clean_phone);
}

/*
 * Cancels a booking by ticket_id.
 * - Frees the PassengerNode and clears the seat in the array.
 * - If the waiting list queue is non-empty, dequeues the front waiting passenger,
 *   assigns them the freed seat, and creates their confirmed passenger record.
 */
EXPORT_FN int cancel_ticket(int ticket_id) {
    PassengerNode *curr = passenger_head;
    PassengerNode *prev = NULL;
    int freed_seat;

    if (ticket_id <= 0) {
        set_message("Invalid Ticket ID. Ticket ID must be a positive number.");
        return RES_ERR_INVALID_INPUT;
    }

    /* Traverse passenger linked list to locate the ticket */
    while (curr != NULL && curr->ticket_id != ticket_id) {
        prev = curr;
        curr = curr->next;
    }

    if (curr == NULL) {
        set_message("Ticket ID %d not found.", ticket_id);
        return RES_ERR_NOT_FOUND;
    }

    freed_seat = curr->seat_number;

    /* Unlink and free the cancelled passenger node */
    if (prev == NULL) {
        passenger_head = curr->next;
    } else {
        prev->next = curr->next;
    }
    free(curr);

    /* Mark seat as free in the 40-seat array */
    seats[freed_seat - 1] = 0;
    booked_count--;

    /* If waiting list has someone, immediately allot the freed seat to the front passenger */
    if (waiting_queue.front != NULL) {
        PassengerNode *promoted = create_and_append_passenger(
            freed_seat,
            waiting_queue.front->name,
            waiting_queue.front->age,
            waiting_queue.front->phone
        );
        if (promoted == NULL) {
            set_message("Ticket %d cancelled (Seat %d freed), but memory failed during waitlist promotion.",
                        ticket_id, freed_seat);
            return RES_ERR_MEMORY;
        }

        dequeue_waiting(NULL, NULL, NULL);

        set_message("Ticket %d cancelled. Seat %d reassigned from waiting list to %s (New Ticket ID: %d).",
                    ticket_id, freed_seat, promoted->name, promoted->ticket_id);
        return RES_CANCELLED_REASSIGNED;
    }

    set_message("Ticket %d cancelled. Seat %d is now available.", ticket_id, freed_seat);
    return RES_OK;
}

/* -------------------------------------------------------------------------
 * Search & Display Operations
 * ------------------------------------------------------------------------- */

/* Linear search in the passenger linked list by ticket_id */
PassengerNode *search_by_ticket_id(int ticket_id) {
    PassengerNode *curr = passenger_head;

    if (ticket_id <= 0) {
        return NULL;
    }

    while (curr != NULL) {
        if (curr->ticket_id == ticket_id) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

/* Returns a formatted search result string for UI / WebAssembly display */
EXPORT_FN const char *search_ticket_info(int ticket_id) {
    int offset = 0;
    PassengerNode *found;

    output_buffer[0] = '\0';

    if (ticket_id <= 0) {
        set_message("Invalid Ticket ID. Enter a positive number.");
        append_output(&offset, "Invalid Ticket ID. Please enter a positive number.");
        return output_buffer;
    }

    found = search_by_ticket_id(ticket_id);
    if (found == NULL) {
        set_message("Ticket ID %d not found.", ticket_id);
        append_output(&offset, "No confirmed booking found for Ticket ID %d.", ticket_id);
        return output_buffer;
    }

    set_message("Ticket ID %d found (Seat %d).", found->ticket_id, found->seat_number);
    append_output(&offset,
                  "Ticket ID : %d\n"
                  "Seat No   : %d\n"
                  "Name      : %s\n"
                  "Age       : %d\n"
                  "Phone     : %s",
                  found->ticket_id, found->seat_number,
                  found->name, found->age, found->phone);
    return output_buffer;
}

/* Lists all available seat numbers from the 40-seat array */
EXPORT_FN const char *list_available_seats(void) {
    int offset = 0;
    int i;
    int count = 0;

    output_buffer[0] = '\0';
    append_output(&offset, "Available Seats (%d / %d):\n", MAX_SEATS - booked_count, MAX_SEATS);

    for (i = 0; i < MAX_SEATS; i++) {
        if (seats[i] == 0) {
            append_output(&offset, "%s%d", (count > 0) ? ", " : "", i + 1);
            count++;
        }
    }

    if (count == 0) {
        append_output(&offset, "None (Bus is full)");
    }

    return output_buffer;
}

/* Lists all booked seats along with their assigned ticket ID and passenger name */
EXPORT_FN const char *list_booked_seats(void) {
    int offset = 0;
    int i;
    int count = 0;

    output_buffer[0] = '\0';
    append_output(&offset, "Booked Seats (%d / %d):\n", booked_count, MAX_SEATS);

    for (i = 0; i < MAX_SEATS; i++) {
        if (seats[i] != 0) {
            PassengerNode *p = search_by_ticket_id(seats[i]);
            if (p != NULL) {
                append_output(&offset, "Seat %2d -> Ticket #%d (%s, Age %d)\n",
                              i + 1, p->ticket_id, p->name, p->age);
            } else {
                append_output(&offset, "Seat %2d -> Ticket #%d\n", i + 1, seats[i]);
            }
            count++;
        }
    }

    if (count == 0) {
        append_output(&offset, "No seats are currently booked.");
    }

    return output_buffer;
}

/* Appends formatted waiting list queue entries into output_buffer */
static void append_waiting_list(int *offset) {
    WaitNode *w_curr = waiting_queue.front;
    int pos = 1;

    append_output(offset, "--- Waiting List (Linked-List Queue: %d) ---\n", waiting_queue.count);
    if (w_curr == NULL) {
        append_output(offset, "Waiting list is empty.\n");
    } else {
        while (w_curr != NULL) {
            append_output(offset,
                          "Pos #%d | %-20s | Age: %3d | Phone: %s\n",
                          pos, w_curr->name, w_curr->age, w_curr->phone);
            w_curr = w_curr->next;
            pos++;
        }
    }
}

/* Lists all passengers currently in the waiting list queue */
EXPORT_FN const char *list_waiting_list(void) {
    int offset = 0;

    output_buffer[0] = '\0';
    append_waiting_list(&offset);
    return output_buffer;
}

/* Displays all confirmed passenger records and the waiting list queue */
EXPORT_FN const char *display_all_records(void) {
    int offset = 0;
    PassengerNode *p_curr = passenger_head;

    output_buffer[0] = '\0';
    append_output(&offset,
                  "=== BUS RESERVATION SUMMARY ===\n"
                  "Booked: %d / %d | Available: %d | Waiting List: %d\n\n",
                  booked_count, MAX_SEATS, MAX_SEATS - booked_count, waiting_queue.count);

    append_output(&offset, "--- Confirmed Passengers (Linked List) ---\n");
    if (p_curr == NULL) {
        append_output(&offset, "No confirmed passengers.\n");
    } else {
        while (p_curr != NULL) {
            append_output(&offset,
                          "Ticket #%d | Seat %2d | %-20s | Age: %3d | Phone: %s\n",
                          p_curr->ticket_id, p_curr->seat_number,
                          p_curr->name, p_curr->age, p_curr->phone);
            p_curr = p_curr->next;
        }
    }

    append_output(&offset, "\n");
    append_waiting_list(&offset);

    return output_buffer;
}

/* -------------------------------------------------------------------------
 * Helper Getters for UI / WebAssembly
 * ------------------------------------------------------------------------- */

EXPORT_FN int get_seat_ticket_id(int seat_number) {
    if (seat_number < 1 || seat_number > MAX_SEATS) {
        return -1;
    }
    return seats[seat_number - 1];
}

EXPORT_FN int get_booked_count(void) {
    return booked_count;
}

EXPORT_FN int get_available_count(void) {
    return MAX_SEATS - booked_count;
}

EXPORT_FN int get_waiting_count(void) {
    return waiting_queue.count;
}

EXPORT_FN const char *get_last_message(void) {
    return last_message;
}

/* Appends a JSON-escaped string into output_buffer */
static void append_json_string(int *offset, const char *str) {
    size_t i;

    append_output(offset, "\"");
    for (i = 0; str[i] != '\0'; i++) {
        if (str[i] == '"' || str[i] == '\\') {
            append_output(offset, "\\%c", str[i]);
        } else {
            append_output(offset, "%c", str[i]);
        }
    }
    append_output(offset, "\"");
}

/* Serializes the confirmed passenger linked list as JSON for UI display */
EXPORT_FN const char *get_passengers_json(void) {
    int offset = 0;
    PassengerNode *curr = passenger_head;
    int first = 1;

    output_buffer[0] = '\0';
    append_output(&offset, "[");
    while (curr != NULL) {
        append_output(&offset, "%s{\"ticketId\":%d,\"seat\":%d,\"name\":",
                      first ? "" : ",", curr->ticket_id, curr->seat_number);
        append_json_string(&offset, curr->name);
        append_output(&offset, ",\"age\":%d,\"phone\":", curr->age);
        append_json_string(&offset, curr->phone);
        append_output(&offset, "}");
        first = 0;
        curr = curr->next;
    }
    append_output(&offset, "]");
    return output_buffer;
}

/* Serializes the waiting list queue as JSON for UI display */
EXPORT_FN const char *get_waiting_json(void) {
    int offset = 0;
    WaitNode *curr = waiting_queue.front;
    int pos = 1;
    int first = 1;

    output_buffer[0] = '\0';
    append_output(&offset, "[");
    while (curr != NULL) {
        append_output(&offset, "%s{\"pos\":%d,\"name\":", first ? "" : ",", pos);
        append_json_string(&offset, curr->name);
        append_output(&offset, ",\"age\":%d,\"phone\":", curr->age);
        append_json_string(&offset, curr->phone);
        append_output(&offset, "}");
        first = 0;
        pos++;
        curr = curr->next;
    }
    append_output(&offset, "]");
    return output_buffer;
}
