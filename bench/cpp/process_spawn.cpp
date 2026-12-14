// posix_spawn and waitpid.
#include <cstdint>
#include <cstdio>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
int main() {
    uint64_t ok = 0; char prog[] = "/bin/true"; char* argv[] = {prog, nullptr};
    for (int i = 0; i < 1000; ++i) { pid_t pid; if (posix_spawn(&pid, prog, nullptr, nullptr, argv, environ) != 0) continue; int st; waitpid(pid, &st, 0); if (WIFEXITED(st) && WEXITSTATUS(st) == 0) ++ok; }
    std::printf("%llu\n", (unsigned long long)ok);
}
