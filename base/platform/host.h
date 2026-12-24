#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct HostPool HostPool;

#define HOST_FOREVER UINT64_MAX
#define HOST_ANY_CORE UINT64_MAX

enum { HOST_PRIORITY_GPU = 256, HOST_PRIORITY_NORMAL = 700 };

uint64_t host_now(void);
void host_sleep(uint64_t ns);
bool host_wait(uint32_t *at, uint32_t expected, uint64_t ns);
void host_wake(uint32_t *at, bool all);
void host_yield(void);

bool host_thread_start(void (*run)(void *), void *argument, size_t stack, const char *name, uint32_t priority, uint64_t cores);
_Noreturn void host_thread_exit(void);
void host_flush_denormals(bool on);
void *host_thread_local(void);
void host_set_thread_local(void *value);

HostPool *host_pool_create(uint64_t size);
bool host_pool_map(HostPool *pool, void *at, uint64_t offset, uint64_t size);
void *host_reserve(uint64_t size, uint64_t align);
bool host_commit(void *at, uint64_t size);
void host_release(void *at, uint64_t size);
uint64_t host_memory_used(void);

const char *host_data_folder(void);
const char *host_user_folder(void);
void host_log(const char *text, size_t size);
_Noreturn void host_abort(void);
uint64_t host_symbol(uint64_t pc, const char **name);
void host_install_crash_report(void (*report)(uint64_t pc, uint64_t address, const uint64_t *registers));
