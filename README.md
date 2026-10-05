# SimpleShell

A basic Unix shell implemented in C for Operating Systems Assignment 2.

### Features
- Execute Unix commands using `fork()` and `execvp()`
- Support `cd` and `history`
- Support pipelines using `|`
- Track PIDs and execution time
- Handle `Ctrl+C` using `SIGINT`

### Run

```bash
gcc SimpleShell.c -o SimpleShell
./SimpleShell
