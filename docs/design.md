# Design

## Architecture

```
 client A ──┐                ┌───────────── chat_server ─────────────┐
 (2 threads)│   TCP socket   │ main thread: accept() loop            │
            ├───────────────►│   └─ one handler thread per client    │
 client B ──┤                │        reads line → protocol_parse()  │
 (2 threads)│                │        → dispatch() → reply/broadcast │
            │                │                                       │
 client C ──┘                │ ClientList (array + mutex)            │
                             └───────────────────────────────────────┘
```

The code is split so that each file has one job and the parts that do not
touch the network can be tested without it:

| Module | Job | Depends on |
|---|---|---|
| `protocol` | turn untrusted text into a validated `Command` | nothing |
| `client_list` | who is online; send to one / to all | `net` |
| `net` | sockets, sending whole buffers, splitting a stream into lines | nothing |
| `server.c` / `client.c` | `main()`, threads, glue | all of the above |

## Wire protocol

Plain text, one message per line, `\n`-terminated (a `\r` before it is
ignored). We chose text over a binary format because it can be debugged with
`nc` and read in logs. Because TCP is a byte stream, a line can arrive split
across several `recv()` calls or several lines in one; `LineReader` rebuilds
whole lines and drops any line longer than `CHAT_LINE_MAX` instead of
overflowing a buffer.

## Design twice: how should the server serve many clients?

**Design A — one thread per client (chosen).** The main thread blocks in
`accept()`; each client gets a thread that blocks in `recv()`. The code for
one client reads top to bottom like a single-user program. The price is
shared state: the client table is touched by every thread, so it hides its
mutex behind functions (`cl_add`, `cl_broadcast`, …) and callers can never
forget to lock.

**Design B — one thread with `select()`/`poll()`.** A single loop waits on all
sockets at once and handles whichever is ready. No locks are needed, but
every client's state (half-read lines, current name) must be kept in tables
and the logic becomes an event-driven state machine. We dropped it because
it is harder to read and the course's focus was threads.

Known limitation of A: `cl_broadcast` sends while holding the lock, so one
client that stops reading could slow everyone down once its socket buffer
fills. For a classroom-sized chat this does not happen in practice; the fix
would be a per-client outgoing queue with its own writer thread.

## Ideas that did not survive

- **Passing raw `char *` lines straight to the handlers.** Every handler had
  to re-check lengths and names. Moving all checks into `protocol_parse()`
  ("parse, don't validate") means the rest of the server only ever sees a
  `Command` that is already valid.
- **Lookup by name for everything.** A user can rename at any time, so the
  server identifies a client by its slot id and only uses names for `/msg`.
- **Finding a client by name while ignoring itself.** Our first `cl_add`
  generated `guest<id>` and checked uniqueness with a search that could
  return the new client's own slot. Unit tests exposed it; the search now
  takes an "except" id.
- **Truncating the `/list` output with `snprintf` alone.** `snprintf` writes
  a partial name when it runs out of room ("guest0, gu"). A unit test caught
  it; we now cut back to the last complete name.

## Error handling

- Every user error becomes a `ParseStatus` and a `!`-prefixed reply; the
  connection stays open.
- Names are restricted to `[A-Za-z0-9_-]{1,16}` and are unique
  case-insensitively, so users cannot impersonate each other with `Alice`
  vs `alice`.
- Control characters in messages are replaced with `?`, so nobody can send
  terminal escape codes that recolour or clear other users' screens.
- `SIGPIPE` is ignored so that writing to a client that just disconnected
  returns an error instead of killing the server.
- A full server answers new connections with a message and closes them.
- Programmer errors (e.g. passing `NULL` to `protocol_parse`) are caught with
  `assert`, user errors never are.
