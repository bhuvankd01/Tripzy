/*
 * Bus Reservation Management System - Frontend Controller (app.js)
 * ----------------------------------------------------------------
 * Rules followed:
 *   - HTML/CSS/JS is used ONLY for display and user input.
 *   - All booking, search, cancel, validation, and queue logic runs in C
 *     compiled to WebAssembly (web/wasm/reservation.js + reservation.wasm).
 */

(function () {
    "use strict";

    /* Status codes matching ReservationStatus enum in src/reservation.h */
    const RES_OK = 1;
    const RES_WAITLISTED = 2;
    const RES_CANCELLED_REASSIGNED = 3;

    /* References to wrapped C functions (populated only after WASM runtime is ready) */
    let cApi = null;
    let wasmReady = false;
    let selectedSeat = null;

    /* DOM elements */
    const statusBanner = document.getElementById("status-banner");
    const countBooked = document.getElementById("count-booked");
    const countAvailable = document.getElementById("count-available");
    const countWaiting = document.getElementById("count-waiting");

    const seatGrid = document.getElementById("seat-grid");
    const busFullNotice = document.getElementById("bus-full-notice");

    const bookingForm = document.getElementById("booking-form");
    const bookSeatInput = document.getElementById("book-seat");
    const bookNameInput = document.getElementById("book-name");
    const bookAgeInput = document.getElementById("book-age");
    const bookPhoneInput = document.getElementById("book-phone");
    const bookSubmitBtn = document.getElementById("book-submit-btn");

    const searchForm = document.getElementById("search-form");
    const searchTicketInput = document.getElementById("search-ticket-id");
    const searchSubmitBtn =
        document.getElementById("search-submit-btn") ||
        (searchForm ? searchForm.querySelector('button[type="submit"]') : null);
    const searchResultBox = document.getElementById("search-result");

    const cancelForm = document.getElementById("cancel-form");
    const cancelTicketInput = document.getElementById("cancel-ticket-id");
    const cancelSubmitBtn =
        document.getElementById("cancel-submit-btn") ||
        (cancelForm ? cancelForm.querySelector('button[type="submit"]') : null);

    const waitingListBody = document.getElementById("waiting-list-body");
    const recordsTableBody = document.getElementById("records-table-body");
    const dequeueBtn = document.getElementById("dequeue-btn");
    const resetBtn = document.getElementById("reset-btn");

    /* Enables or disables action buttons until the WebAssembly runtime is initialized */
    function setControlsEnabled(enabled) {
        const buttons = [bookSubmitBtn, searchSubmitBtn, cancelSubmitBtn, dequeueBtn, resetBtn];
        for (const btn of buttons) {
            if (btn) {
                btn.disabled = !enabled;
            }
        }
    }

    /* Displays a status message in the top banner */
    function showBanner(message, type) {
        statusBanner.textContent = message;
        statusBanner.className = "status-banner status-" + type;
    }

    /* Maps C return codes to banner severity levels */
    function bannerTypeForStatus(statusCode) {
        if (statusCode === RES_OK) {
            return "success";
        }
        if (statusCode === RES_WAITLISTED || statusCode === RES_CANCELLED_REASSIGNED) {
            return "warning";
        }
        if (statusCode < 0) {
            return "error";
        }
        return "info";
    }

    /* Converts text field into a 32-bit C integer; passes fallback when invalid/blank/out-of-range */
    function toCInt(rawValue, emptyFallback) {
        const trimmed = String(rawValue).trim();
        if (trimmed === "") {
            return emptyFallback;
        }
        if (!/^-?\d+$/.test(trimmed)) {
            return -1;
        }
        const parsed = Number.parseInt(trimmed, 10);
        if (!Number.isSafeInteger(parsed) || parsed < -2147483648 || parsed > 2147483647) {
            return -1;
        }
        return parsed;
    }

    /* Binds C functions exported from reservation.c via Emscripten cwrap */
    function bindCFunctions(wasmModule) {
        cApi = {
            initSystem: wasmModule.cwrap("init_system", null, []),
            bookSeat: wasmModule.cwrap("book_seat", "number", ["number", "string", "number", "string"]),
            cancelTicket: wasmModule.cwrap("cancel_ticket", "number", ["number"]),
            searchTicketInfo: wasmModule.cwrap("search_ticket_info", "string", ["number"]),
            dequeueWaiting: wasmModule.cwrap("dequeue_waiting", "number", ["number", "number", "number"]),
            getSeatTicketId: wasmModule.cwrap("get_seat_ticket_id", "number", ["number"]),
            getBookedCount: wasmModule.cwrap("get_booked_count", "number", []),
            getAvailableCount: wasmModule.cwrap("get_available_count", "number", []),
            getWaitingCount: wasmModule.cwrap("get_waiting_count", "number", []),
            getLastMessage: wasmModule.cwrap("get_last_message", "string", []),
            getPassengersJson: wasmModule.cwrap("get_passengers_json", "string", []),
            getWaitingJson: wasmModule.cwrap("get_waiting_json", "string", [])
        };
    }

    /* Updates dashboard counts and bus-full UI state from C getters */
    function renderDashboard() {
        const booked = cApi.getBookedCount();
        const available = cApi.getAvailableCount();
        const waiting = cApi.getWaitingCount();
        const isFull = available === 0;

        countBooked.textContent = String(booked);
        countAvailable.textContent = String(available);
        countWaiting.textContent = String(waiting);

        busFullNotice.classList.toggle("hidden", !isFull);
        bookSubmitBtn.textContent = isFull ? "Join Waiting List" : "Book Seat";
        bookSeatInput.disabled = isFull;
        if (isFull) {
            bookSeatInput.value = "";
            selectedSeat = null;
        }
    }

    /* Renders the 40-seat bus map directly from C's seats[40] array */
    function renderSeatMap() {
        seatGrid.innerHTML = "";

        for (let seat = 1; seat <= 40; seat++) {
            const ticketId = cApi.getSeatTicketId(seat);
            const isBooked = ticketId > 0;

            const btn = document.createElement("button");
            btn.type = "button";
            btn.className = "seat-btn " + (isBooked ? "seat-booked" : "seat-free");
            if (!isBooked && selectedSeat === seat) {
                btn.classList.add("seat-selected");
            }

            const numSpan = document.createElement("span");
            numSpan.textContent = String(seat);

            const subSpan = document.createElement("span");
            subSpan.className = "seat-subtext";
            subSpan.textContent = isBooked ? "#" + ticketId : "Free";

            btn.appendChild(numSpan);
            btn.appendChild(subSpan);

            btn.title = isBooked
                ? "Seat " + seat + " - Booked (Ticket #" + ticketId + ")"
                : "Seat " + seat + " - Available";

            btn.addEventListener("click", function () {
                if (!isBooked) {
                    selectedSeat = seat;
                    bookSeatInput.value = String(seat);
                    renderSeatMap();
                } else {
                    /* Clicking a booked seat inspects its ticket in C and prefills cancel input */
                    searchTicketInput.value = String(ticketId);
                    cancelTicketInput.value = String(ticketId);
                    searchResultBox.textContent = cApi.searchTicketInfo(ticketId);
                    showBanner("Selected booked Seat " + seat + " (Ticket #" + ticketId + ").", "info");
                }
            });

            seatGrid.appendChild(btn);
        }
    }

    /* Helper to create a table row from an array of cell text values */
    function createRow(values) {
        const tr = document.createElement("tr");
        for (const val of values) {
            const td = document.createElement("td");
            td.textContent = String(val);
            tr.appendChild(td);
        }
        return tr;
    }

    /* Renders the Waiting List table from C's linked-list queue */
    function renderWaitingList() {
        const waiting = JSON.parse(cApi.getWaitingJson());
        waitingListBody.innerHTML = "";

        if (waiting.length === 0) {
            const tr = document.createElement("tr");
            const td = document.createElement("td");
            td.colSpan = 4;
            td.className = "empty-cell";
            td.textContent = "Waiting list is empty.";
            tr.appendChild(td);
            waitingListBody.appendChild(tr);
            return;
        }

        for (const item of waiting) {
            waitingListBody.appendChild(
                createRow(["#" + item.pos, item.name, item.age, item.phone])
            );
        }
    }

    /* Renders the Confirmed Passengers table from C's singly linked list */
    function renderRecordsTable() {
        const passengers = JSON.parse(cApi.getPassengersJson());
        recordsTableBody.innerHTML = "";

        if (passengers.length === 0) {
            const tr = document.createElement("tr");
            const td = document.createElement("td");
            td.colSpan = 5;
            td.className = "empty-cell";
            td.textContent = "No confirmed passengers yet.";
            tr.appendChild(td);
            recordsTableBody.appendChild(tr);
            return;
        }

        for (const p of passengers) {
            recordsTableBody.appendChild(
                createRow(["#" + p.ticketId, p.seat, p.name, p.age, p.phone])
            );
        }
    }

    /* Refreshes every screen section from C state */
    function renderAll() {
        renderDashboard();
        renderSeatMap();
        renderWaitingList();
        renderRecordsTable();
    }

    /* Event: Book Seat / Join Waiting List */
    bookingForm.addEventListener("submit", function (event) {
        event.preventDefault();
        if (!wasmReady || !cApi) {
            showBanner("WebAssembly is still loading. Please wait a moment and try again.", "warning");
            return;
        }

        const seatNumber = toCInt(bookSeatInput.value, 0);
        const name = bookNameInput.value;
        const age = toCInt(bookAgeInput.value, -1);
        const phone = bookPhoneInput.value;

        const status = cApi.bookSeat(seatNumber, name, age, phone);
        showBanner(cApi.getLastMessage(), bannerTypeForStatus(status));

        if (status === RES_OK || status === RES_WAITLISTED) {
            bookingForm.reset();
            selectedSeat = null;
        }
        renderAll();
    });

    /* Event: Keep seat highlight synced when typing seat number manually */
    bookSeatInput.addEventListener("input", function () {
        const parsed = toCInt(bookSeatInput.value, -1);
        selectedSeat = parsed >= 1 && parsed <= 40 ? parsed : null;
        if (wasmReady && cApi) {
            renderSeatMap();
        }
    });

    /* Event: Search by Ticket ID */
    searchForm.addEventListener("submit", function (event) {
        event.preventDefault();
        if (!wasmReady || !cApi) {
            return;
        }

        const ticketId = toCInt(searchTicketInput.value, -1);
        const resultText = cApi.searchTicketInfo(ticketId);
        searchResultBox.textContent = resultText;

        const found = resultText.startsWith("Ticket ID :");
        showBanner(cApi.getLastMessage(), found ? "success" : "error");
    });

    /* Event: Cancel Ticket by ID */
    cancelForm.addEventListener("submit", function (event) {
        event.preventDefault();
        if (!wasmReady || !cApi) {
            return;
        }

        const ticketId = toCInt(cancelTicketInput.value, -1);
        const status = cApi.cancelTicket(ticketId);
        showBanner(cApi.getLastMessage(), bannerTypeForStatus(status));

        if (status > 0) {
            cancelForm.reset();
        }
        renderAll();
    });

    /* Event: Dequeue Front Passenger from Waiting List */
    dequeueBtn.addEventListener("click", function () {
        if (!wasmReady || !cApi) {
            return;
        }

        const status = cApi.dequeueWaiting(0, 0, 0);
        showBanner(cApi.getLastMessage(), bannerTypeForStatus(status));
        renderAll();
    });

    /* Event: Reset System (calls C's init_system which frees all memory) */
    resetBtn.addEventListener("click", function () {
        if (!wasmReady || !cApi) {
            return;
        }

        cApi.initSystem();
        bookingForm.reset();
        searchForm.reset();
        cancelForm.reset();
        selectedSeat = null;
        searchResultBox.textContent = "Enter a Ticket ID to search passenger details.";
        showBanner(cApi.getLastMessage(), "info");
        renderAll();
    });

    /* Await modularized Emscripten factory before calling any C function */
    async function initWasm() {
        setControlsEnabled(false);

        if (typeof createReservationModule !== "function") {
            showBanner("Failed to load WebAssembly glue script (wasm/reservation.js).", "error");
            return;
        }

        try {
            const wasmModule = await createReservationModule();

            bindCFunctions(wasmModule);
            wasmReady = true;

            cApi.initSystem();
            setControlsEnabled(true);
            showBanner(cApi.getLastMessage(), "info");
            renderAll();
        } catch (err) {
            showBanner("WebAssembly failed to load (" + err.message + "). Serve via a local HTTP server.", "error");
        }
    }

    initWasm();
})();
