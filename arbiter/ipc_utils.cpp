#include "ipc_utils.h"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <iostream>

// called by hip and asp to join the shared memory
GameState* shm_attach() {
    int fd = shm_open(SHM_NAME, O_RDWR, 0666);
    if (fd == -1) {
        perror("shm_open (attach)");
        return nullptr;
    }
    GameState* state = static_cast<GameState*>(
        mmap(nullptr, sizeof(GameState), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
    );
    close(fd);
    if (state == MAP_FAILED) {
        perror("mmap (attach)");
        return nullptr;
    }
    return state;
}

// called by hip and asp to leave the shared memory
void shm_detach(GameState* state) {
    if (state && state != MAP_FAILED)
        munmap(state, sizeof(GameState));
}

void append_action_log(GameState* state, const char* msg) {
    sem_wait(&state->state_mutex);
    int idx = (state->log_head + state->log_count) % MAX_LOG_ENTRIES;
    strncpy(state->action_log[idx], msg, MAX_LOG_LEN - 1);
    state->action_log[idx][MAX_LOG_LEN - 1] = '\0';
    if (state->log_count < MAX_LOG_ENTRIES)
        state->log_count++;
    else
        state->log_head = (state->log_head + 1) % MAX_LOG_ENTRIES;
    sem_post(&state->state_mutex);
}

void dump_action_log(const GameState* state) {
    for (int i = 0; i < state->log_count; i++) {
        int idx = (state->log_head + i) % MAX_LOG_ENTRIES;
        printf("[LOG] %s\n", state->action_log[idx]);
    }
}