# Design

## Architecture

```
 alice ────┐                ┌───────────── chat_server ─────────────┐
 (2 threads)│   TCP socket   │ main thread: accept() loop            │
            ├───────────────►│   └─ one handle_client thread per user│
 bob ───────┤                │        read_line → parse_command      │
 (2 threads)│                │        → run_command → reply / forward│
            │                │                                       │
 carol ─────┘                │ ClientList (array + mutex)            │
                             └───────────────────────────────────────┘
```

Each file has one job, and the parts that do not touch the network can be
tested without it:

| Module | Job | Depends on |
|---|---|---|
| `protocol` | turn untrusted text into a checked `Command` | nothing |
| `client_list` | who is online; send to one / to all / a file | `net` |
| `net` | open connections, send all bytes, read lines and raw bytes | nothing |
| `server.c` / `client.c` | `main()`, threads, glue | all of the above |

## Wire protocol

Plain text, one command per line, ending in `\n` (a `\r` before it is
ignored). Text instead of a binary format so it can be read in logs and
tested by hand with `nc`. TCP is a byte stream, so a line can arrive in
pieces or several lines can arrive together; `read_line` rebuilds whole
lines and skips any line longer than `MAX_LINE_LENGTH` instead of
overflowing a buffer.

## Design twice (1): how does the server serve many users at once?

**Design A: one thread per user (chosen).** The main thread waits in
`accept()`; each user gets a thread that waits in `recv()`. The code for one
user reads top to bottom like a single-user program. The cost is shared
state: every thread uses the user list, so the list hides its mutex inside
its functions (`client_list_add`, `client_list_send_to_all`, ...) and no
caller can forget to lock.

**Design B: one thread with `select()`/`poll()`.** A single loop waits on all
sockets at once and handles whichever is ready. No locks are needed, but
every user's half-finished state (a half-read line, a half-received file)
must be stored in tables, and the logic becomes an event-driven state
machine. We dropped it because it is harder to read.

## Design twice (2): how is a file sent?

**Design A: send it inside a text line, encoded as Base64.** Keeps the
protocol "text only", but makes files 33% larger, needs an encoder and a
decoder, and a 10 MB file would not fit in one line.

**Design B: a header line, then the raw bytes (chosen).**
`/file <name> <filename> <size>` is followed by exactly `<size>` bytes. The
reader knows how many bytes belong to the file, so the bytes may contain
anything, even `\n` or `\0`. The server forwards the same format to the
receiver, with the sender's name in place of the receiver's, so the
client reuses `parse_command` to understand it. Users type
`/send <name> <path>`; only the client creates `/file` lines.

Three rules keep the byte stream from getting out of step:

1. The server always reads the file bytes, even if the receiver does not
   exist, so they are never mistaken for chat lines.
2. If a `/file` header is malformed, the server cannot know where the file
   ends, so it closes that connection.
3. The header and the bytes are sent to the receiver while holding the
   list's lock, so no other message can be sent between them.

## Known limitations

- Sending happens while holding the list's lock. A user whose connection
  stops reading could slow everyone down once their socket buffer is full,
  and a 10 MB file holds the lock while it is being sent. For a classroom
  chat this does not matter; the fix would be an outgoing queue per user
  with its own sending thread.
- The server keeps a whole file in memory while forwarding it (at most
  10 MB per user sending at that moment).
- A received file overwrites a file with the same name in `downloads/`.

## Ideas that did not survive

- **Passing raw text straight to the command handlers.** Every handler had
  to check lengths and names again. Now all checks happen once in
  `parse_command`, and the rest of the server only sees checked `Command`s.
- **Finding users by name for everything.** A user can rename at any time,
  so the server identifies users by their slot id and uses names only to
  find the receiver of `/msg` and `/send`.
- **Bug found by the tests:** the first `client_list_add` checked that the
  new "guest" name was unique with a search that could find the new user's
  own slot. The search now takes a slot to skip.
- **Bug found by the tests:** `/list` cut with `snprintf` alone left half a
  name ("guest0, gu"). It now cuts back to the last complete name.
- **Short, abbreviated names** (`cl_add`, `lr_read_line`) made the code hard
  to read for someone new; everything was renamed to full words
  (`client_list_add`, `read_line`).

## Error handling and input checks

- Every user mistake becomes a `ParseResult` and a reply starting with `!`;
  the connection stays open (except for a malformed `/file`, see above).
- Names: 1-16 letters, digits, `_` or `-`, unique ignoring case, so nobody
  can pose as `Alice` while `alice` is online.
- File names: only letters, digits, `.`, `_`, `-`, and not starting with
  `.`, so a sender cannot write outside `downloads/` with `../something`.
- Control characters in messages become `?`, so nobody can send terminal
  codes that clear or recolor other users' screens.
- `SIGPIPE` is ignored, so writing to a user who just left returns an error
  instead of killing the server.
- A full server tells new users so and closes their connection.
- Bugs in our own code (e.g. `parse_command(NULL, ...)`) are caught with
  `assert`; user mistakes never are.
