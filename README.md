# Tic-Tac-Toe NxN (Minimax + Alpha-Beta + Iterative Deepening)

Client/server implementation for the generalized N×N Tic-Tac-Toe assignment
(align M symbols in any of 8 directions, TMO-second move limit per player).

## Files

- `server.c` — server provided by Mr. Hidouci (unmodified).
- `client.c` — client provided by Mr. Hidouci, completed with:
  - a real **estimation function** (window/heuristic scoring, replacing the
    original random placeholder)
  - **iterative deepening** (depth 1 → HMAX) with a **SIGALRM-based timeout**,
    so the client always answers within TMO seconds even on large grids /
    deep search

## Requirements

- A POSIX environment: Linux, macOS, or **WSL on Windows** (the code uses
  `sys/socket.h`, `signal.h`/`alarm()`, which don't exist on native Windows).
- `gcc` (any recent version).

> **Windows users:** open a WSL (Ubuntu) terminal, not PowerShell/CMD, for
> every command below. Native Windows `gcc` will fail with
> `fatal error: sys/socket.h: No such file or directory` — that's expected
> and not fixable by flags; just use WSL.

## 1) Compile

From the project folder, in a POSIX/WSL terminal:

```bash
gcc -Wall -O2 -o server server.c
gcc -Wall -O2 -o client client.c -lm
```

- `-lm` is **required** for the client (the estimation function uses
  `pow()` and `tanh()` from `math.h`) — omit it and you'll get an
  `undefined reference to 'pow'/'tanh'` link error.
- A handful of harmless warnings (unused variables, printf format on
  `score`) are expected and come from the original unmodified code — not
  an error, safe to ignore.

## 2) Run — 3 terminals

Open **3 separate terminals** (all WSL/Linux/macOS), all in this same folder.

**Terminal 1 — server** (grid size N, alignment length M, timeout TMO in
seconds):
```bash
./server 7 4 3
```

**Terminal 2 — first client** (HMAX = max search depth):
```bash
./client 5
```
It will then prompt interactively:
```
Player name ?           -> type any name, Enter
Server IP addr ? (127.0.0.1) -> just press Enter (default)
Server Port Number ? (12345) -> just press Enter (default)
```

**Terminal 3 — second client**, same pattern, pick a different HMAX to
compare strengths (e.g. `./client 1` plays purely off the estimation
function with no lookahead):
```bash
./client 1
```

The board is displayed as text in the **server** window after every move.
The game ends automatically — server prints the winner, and each client
prints `gameover cost = -1 / 0 / 1` (-1 = O wins, 0 = draw, 1 = X wins).

## 3) Tuning the estimation function (optional)

Three `#define`s near the top of `client.c` control its behavior:

| Constant               | Effect                                                              |
|------------------------|----------------------------------------------------------------------|
| `SAFETY_MARGIN`        | Seconds subtracted from TMO before the alarm fires (default 1s)    |
| `WINDOW_WEIGHT_BASE`   | How steeply a window's score grows as it fills with one symbol      |
| `ESTIM_SCALE_DIVISOR`  | Normalizes the raw heuristic sum into (-1, 1) via `tanh()`          |

Change a value, recompile, and re-test — no other code changes needed.

## Known pre-existing quirk (not introduced by our changes)

The `gameover` message parsing in `main()` occasionally misreads the final
cost value (e.g. printing a garbage number instead of -1/0/1) because the
receive buffer isn't cleared between `recv()` calls. The server-side result
is always correct regardless; this only affects a client's own printed log
line. Harmless for grading, but worth knowing if you see it.
