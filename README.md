# C-Chat

A multi-user chat that runs in the terminal, written in C11 with POSIX
sockets and threads. One server, up to 32 users at once. Everyone sees
public messages, users can send private messages to each other, and they
can send files (up to 10 MB) to each other.

```
$ ./build/chat_client 127.0.0.1 5555 alice
* Welcome, guest0! Type /help for commands.
* guest0 is now known as alice
* bob joined
[bob] hi everyone
hello bob!
/msg bob are you coming to class?
[PM to bob] are you coming to class?
```

## Requirements

- macOS or Linux
- CMake 3.16+, a C11 compiler and a C++17 compiler (for the tests)
- GoogleTest (optional: downloaded automatically if not installed)

The easiest way to get all of them is the conda environment:

```bash
conda env create -f environment.yml
conda activate c-chat
```

## Build

```bash
cmake -S . -B build
cmake --build build
```

This produces `build/chat_server` and `build/chat_client`.

## Run

Start the server (default port 5555):

```bash
./build/chat_server          # or: ./build/chat_server 6000
```

In other terminals (or on other computers on the same network), start clients:

```bash
./build/chat_client                           # 127.0.0.1:5555, guest name
./build/chat_client 127.0.0.1 5555 alice      # host, port, nickname
```

To connect from another computer, use the server machine's IP address
instead of `127.0.0.1`.

### Commands

| Type | Effect |
|---|---|
| `any text` | send to everyone |
| `/nick <name>` | change your name (1–16 letters, digits, `_` or `-`) |
| `/msg <name> <text>` | private message |
| `/send <name> <file>` | send a file (max 10 MB); the receiver finds it in `downloads/` |
| `/list` | who is online |
| `/help` | list commands |
| `/quit` (or Ctrl-D) | leave |

Lines starting with `*` come from the server, `!` marks an error, and
`[name]` is a message from that user.

## Test

```bash
ctest --test-dir build --output-on-failure
```

- **Unit tests** (GoogleTest): input parsing and validation, the user
  list including a test with 8 threads at once, port parsing, splitting the
  byte stream into lines, and reading file bytes.
- **End-to-end test** (`tests/end_to_end.sh`): starts a real server and two
  clients, checks that public and private messages arrive, and sends a
  200 KB file and compares it byte by byte.

Every push runs the same build and tests on Linux and macOS through GitHub
Actions (`.github/workflows/ci.yml`).

## Project layout

```
include/        public headers (one per module)
  config.h        all limits and defaults as #define constants
  log.h           logging macros
  protocol.h      user input -> checked Command (no networking: easy to test)
  client_list.h   list of connected users, protected by a mutex
  net.h           socket helpers, reading lines and file bytes
src/
  protocol.c  client_list.c  net.c    -> library "chatcore"
  server.c        -> chat_server (one thread per user)
  client.c        -> chat_client (one thread types, one thread listens)
tests/          GoogleTest unit tests + end-to-end script
docs/design.md  design decisions and the alternatives we rejected
```

## Design

See [docs/design.md](docs/design.md).
