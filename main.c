#define _GNU_SOURCE // required to expose clone() and CLONE_* flags in sched.h
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h> // required for mount() and MS_* flags
#include <sys/wait.h>
#include <unistd.h>

#define STACK_SIZE (1024 * 1024) // 1MB stack for the child process

// the function the cloned child process will execute
int child_fn(void *arg) {
  printf("Container process started! My isolated PID: %d\n", getpid());

  // changes the hostname inside the isolated UTS namespace
  const char *new_hostname = "tiny-container";
  if (sethostname(new_hostname, strlen(new_hostname)) != 0) {
    perror("sethostname failed");
    return EXIT_FAILURE;
  }

  // @ FILESYSTEM AND MOUNT ISOLATION
  // makes mounts private so changes inside the container don't leak to the host
  if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
    perror("mount private failed");
    return EXIT_FAILURE;
  }

  // traps the process inside the alpine rootfs folder
  if (chroot("./rootfs") != 0) {
    perror("chroot failed");
    return EXIT_FAILURE;
  }

  // moves working directory to the new root so it can't reference anything outside
  if (chdir("/") != 0) {
    perror("chdir failed");
    return EXIT_FAILURE;
  }

  // mounts a fresh /proc so tools like ps only see container processes
  if (mount("proc", "/proc", "proc", 0, NULL) != 0) {
    perror("mount /proc failed");
    return EXIT_FAILURE;
  }




  // prepares arguments to launch a basic shell inside the container
  char *args[] = {"/bin/sh", NULL};

  // replaces the child process image with the shell
  execvp(args[0], args);

  // if execvp returns, something went wrong
  perror("execvp failed");
  return EXIT_FAILURE;
}

int main() {
  printf("Host parent process started. My real PID is: %d\n", getpid());

  // allocates 1MB of heap memory to serve as the stack for the container process
  char *stack = malloc(STACK_SIZE);
  if (stack == NULL) {
    perror("malloc failed to allocate stack");
    exit(EXIT_FAILURE);
  }

  // on x86_64 architecture the stack grows downward from high memory to low memory
  // so it must point clone() to the TOP (end) of the allocated memory block
  char *stack_top = stack + STACK_SIZE;

  // flags to isolate hostname (UTS), process IDs (PID), and mounts (NS)
  // SIGCHLD tells the kernel to notify the parent when the child finishes (so waitpid works)
  int flags = CLONE_NEWUTS | CLONE_NEWPID | CLONE_NEWNS | SIGCHLD; // added CLONE_NEWNS

  // spawns the isolated child process
  pid_t pid = clone(child_fn, stack_top, flags, NULL);
  if (pid == -1) {
    perror("clone failed (Did you run with sudo?)");
    free(stack);
    exit(EXIT_FAILURE);
  }

  // parent waits for the container process to exit
  waitpid(pid, NULL, 0);

  // cleans up allocated memory
  free(stack);
  printf("Container exited cleanly. Back on host.\n");

  return 0;
}