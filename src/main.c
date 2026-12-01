#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "reservation.h"

/* -------------------------------------------------------------------------
 * Safe Console Input Helpers (prevents scanf buffer bugs & infinite loops)
 * ------------------------------------------------------------------------- */

/*
 * Reads a line from stdin into buf.
 * Flushes remaining characters if the user typed more than size - 1 chars.
 * Returns 1 on success, 0 on EOF/error.
 */
static int read_line(const char *prompt, char *buf, size_t size) {
    size_t len;

    if (prompt != NULL) {
        printf("%s", prompt);
        fflush(stdout);
    }

    if (fgets(buf, (int)size, stdin) == NULL) {
        return 0;
    }

    len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
        len--;
    } else if (len == size - 1) {
        /* Input exceeded buffer size; discard the rest of the line */
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {
        }
    }

    if (len > 0 && buf[len - 1] == '\r') {
        buf[len - 1] = '\0';
    }
    return 1;
}

/*
 * Reads and strictly validates an integer from stdin.
 * Returns 1 if a valid integer was parsed into *out_val,
 *         0 if input was invalid (non-numeric or out of int range),
 *        -1 on EOF.
 */
static int read_int(const char *prompt, int *out_val) {
    char line[64];
    char *endptr;
    long val;

    if (!read_line(prompt, line, sizeof(line))) {
        return -1;
    }

    /* Skip leading spaces */
    char *start = line;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    if (*start == '\0') {
        return 0;
    }

    errno = 0;
    val = strtol(start, &endptr, 10);
    if (errno == ERANGE || val < INT_MIN || val > INT_MAX) {
        return 0;
    }

    /* Reject trailing non-whitespace characters such as "12abc" */
    while (*endptr == ' ' || *endptr == '\t') {
        endptr++;
    }
    if (*endptr != '\0') {
        return 0;
    }

    *out_val = (int)val;
    return 1;
}

/* Prompts for passenger name, age, and phone; returns 0 on EOF, 1 otherwise */
static int prompt_passenger_details(char *name, size_t name_sz, int *age, char *phone, size_t phone_sz) {
    int age_status;

    if (!read_line("Enter passenger name: ", name, name_sz)) {
        return 0;
    }

    age_status = read_int("Enter passenger age (1-120): ", age);
    if (age_status == -1) {
        return 0;
    }
    if (age_status == 0) {
        *age = -1; /* Let reservation.c validation report the invalid age */
    }

    if (!read_line("Enter phone number (7-15 digits): ", phone, phone_sz)) {
        return 0;
    }

    return 1;
}

/* -------------------------------------------------------------------------
 * Menu Action Handlers
 * ------------------------------------------------------------------------- */

static int handle_book_seat(void) {
    int seat_number = 0;
    char name[NAME_LEN];
    int age = 0;
    char phone[PHONE_LEN];

    if (get_available_count() > 0) {
        int seat_status = read_int("Enter seat number (1-40): ", &seat_number);
        if (seat_status == -1) {
            return 0;
        }
        if (seat_status == 0) {
            printf("Invalid input. Seat number must be an integer between 1 and %d.\n", MAX_SEATS);
            return 1;
        }
        /* Reject out-of-range or duplicate seat immediately before asking passenger details */
        if (seat_number < 1 || seat_number > MAX_SEATS) {
            printf("Invalid seat number. Choose a seat between 1 and %d.\n", MAX_SEATS);
            return 1;
        }
        if (get_seat_ticket_id(seat_number) != 0) {
            printf("Seat %d is already booked (Ticket #%d). Choose an available seat.\n",
                   seat_number, get_seat_ticket_id(seat_number));
            return 1;
        }
    } else {
        printf("Bus is full (%d/%d seats booked). Passenger will be added to the waiting list.\n",
               get_booked_count(), MAX_SEATS);
        seat_number = 0;
    }

    if (!prompt_passenger_details(name, sizeof(name), &age, phone, sizeof(phone))) {
        return 0;
    }

    book_seat(seat_number, name, age, phone);
    printf("%s\n", get_last_message());
    return 1;
}

static int handle_cancel_ticket(void) {
    int ticket_id = 0;
    int status = read_int("Enter Ticket ID to cancel: ", &ticket_id);

    if (status == -1) {
        return 0;
    }
    if (status == 0) {
        printf("Invalid input. Ticket ID must be a positive integer.\n");
        return 1;
    }

    cancel_ticket(ticket_id);
    printf("%s\n", get_last_message());
    return 1;
}

static int handle_search_ticket(void) {
    int ticket_id = 0;
    int status = read_int("Enter Ticket ID to search: ", &ticket_id);

    if (status == -1) {
        return 0;
    }
    if (status == 0) {
        printf("Invalid input. Ticket ID must be a positive integer.\n");
        return 1;
    }

    printf("\n%s\n", search_ticket_info(ticket_id));
    return 1;
}

static int handle_manage_waiting_list(void) {
    int sub_choice = 0;

    while (1) {
        int status;
        printf("\n--- Manage Waiting List (Count: %d) ---\n", get_waiting_count());
        printf("1. View Waiting List\n");
        printf("2. Add Passenger to Waiting List (Bus Full Only)\n");
        printf("3. Remove Front Passenger (Dequeue)\n");
        printf("4. Back to Main Menu\n");

        status = read_int("Enter choice (1-4): ", &sub_choice);
        if (status == -1) {
            return 0;
        }
        if (status == 0) {
            printf("Invalid choice. Please enter a number from 1 to 4.\n");
            continue;
        }

        switch (sub_choice) {
            case 1:
                printf("\n%s", list_waiting_list());
                break;
            case 2: {
                char name[NAME_LEN];
                int age = 0;
                char phone[PHONE_LEN];

                if (get_available_count() > 0) {
                    printf("Cannot add to waiting list: %d seats are still available. Use Book Seat.\n",
                           get_available_count());
                    break;
                }
                if (!prompt_passenger_details(name, sizeof(name), &age, phone, sizeof(phone))) {
                    return 0;
                }
                enqueue_waiting(name, age, phone);
                printf("%s\n", get_last_message());
                break;
            }
            case 3: {
                char name[NAME_LEN];
                int age = 0;
                char phone[PHONE_LEN];

                if (dequeue_waiting(name, &age, phone) == RES_OK) {
                    printf("Dequeued from waiting list: %s (Age: %d, Phone: %s)\n",
                           name, age, phone);
                } else {
                    printf("%s\n", get_last_message());
                }
                break;
            }
            case 4:
                return 1;
            default:
                printf("Invalid choice. Please enter a number from 1 to 4.\n");
                break;
        }
    }
}

/* -------------------------------------------------------------------------
 * Main Program Entry Point
 * ------------------------------------------------------------------------- */

int main(void) {
    int choice = 0;
    int running = 1;

    init_system();

    while (running) {
        int status;

        printf("\n========================================\n");
        printf("   BUS RESERVATION MANAGEMENT SYSTEM\n");
        printf("========================================\n");
        printf("Booked: %d/%d | Available: %d | Waiting: %d\n",
               get_booked_count(), MAX_SEATS, get_available_count(), get_waiting_count());
        printf("1. Book Seat\n");
        printf("2. Cancel Ticket\n");
        printf("3. Search by Ticket ID\n");
        printf("4. List Available Seats\n");
        printf("5. List Booked Seats\n");
        printf("6. Display All Records\n");
        printf("7. Manage Waiting List\n");
        printf("8. Exit\n");

        status = read_int("Enter your choice (1-8): ", &choice);
        if (status == -1) {
            printf("\nEnd of input reached. Exiting...\n");
            break;
        }
        if (status == 0) {
            printf("Invalid input. Please enter a number between 1 and 8.\n");
            continue;
        }

        switch (choice) {
            case 1:
                if (!handle_book_seat()) {
                    running = 0;
                }
                break;
            case 2:
                if (!handle_cancel_ticket()) {
                    running = 0;
                }
                break;
            case 3:
                if (!handle_search_ticket()) {
                    running = 0;
                }
                break;
            case 4:
                printf("\n%s\n", list_available_seats());
                break;
            case 5:
                printf("\n%s\n", list_booked_seats());
                break;
            case 6:
                printf("\n%s", display_all_records());
                break;
            case 7:
                if (!handle_manage_waiting_list()) {
                    running = 0;
                }
                break;
            case 8:
                running = 0;
                break;
            default:
                printf("Invalid choice. Please enter a number between 1 and 8.\n");
                break;
        }
    }

    free_all_memory();
    printf("Memory freed. Goodbye!\n");
    return 0;
}
