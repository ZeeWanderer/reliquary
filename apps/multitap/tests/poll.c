// Offline x64 Wine client. Poll through the original Unix dispatcher only.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

typedef LONG(WINAPI *Dispatcher)(uint64_t, unsigned, void *);
typedef LONG(WINAPI *Query)(HANDLE, void *, int, void *, SIZE_T, SIZE_T *);
#pragma pack(push, 1)
typedef struct {
  void *input;
  int32_t count;
  uint64_t *handles;
} List;
typedef struct {
  void *input, *out;
  uint64_t pad, action;
} Read;
typedef struct {
  int8_t pressed, active;
} Digital;
typedef struct {
  uint32_t mode;
  float x, y;
  int8_t active;
} Analog;
#pragma pack(pop)

#define NATIVE __attribute__((sysv_abi))
static int first_down = 1;
static int NATIVE connected(void *input, uint64_t *handles) {
  handles[0] = 11;
  handles[1] = 22;
  handles[2] = 33;
  return 3;
}
static Digital NATIVE digital(void *input, uint64_t handle, uint64_t action) {
  if (handle == 11 && action == 5)
    return (Digital){first_down, 1};
  return (Digital){action == 4 + handle / 11, 1};
}
static Analog NATIVE analog(void *input, uint64_t handle, uint64_t action) {
  return (Analog){6, handle == 11 && action == 1 ? .5f : 0,
                  handle == 22 && action == 2 ? -1.f : 0, 1};
}
static void *methods[22] = {[6] = connected, [17] = digital, [21] = analog};
static void **input = methods;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      printf("FAIL %d\n", __LINE__);                                           \
      return 2;                                                                \
    }                                                                          \
  } while (0)
int main(int argc, char **argv) {
  setbuf(stdout, NULL);
  CHECK(argc == 5);
  unsigned frames = atoi(argv[4]);
  HMODULE lib = LoadLibraryW(L"lsteamclient.dll"),
          dll = GetModuleHandleW(L"ntdll.dll");
  CHECK(lib && dll);
  Dispatcher *route =
      (Dispatcher *)GetProcAddress(dll, "__wine_unix_call_dispatcher");
  Query query = (Query)GetProcAddress(dll, "NtQueryVirtualMemory");
  uint64_t table = 0;
  CHECK(query && route && *route);
  CHECK(!query(GetCurrentProcess(), lib, 1000, &table, 8, NULL) && table);
  unsigned c = atoi(argv[1]), d = atoi(argv[2]), a = atoi(argv[3]);
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  for (unsigned i = 0; i < frames; ++i) {
    LARGE_INTEGER t0, t1;
    if (GetFileAttributesA("idle") != INVALID_FILE_ATTRIBUTES) {
      puts("idle");
      while (GetFileAttributesA("idle") != INVALID_FILE_ATTRIBUTES)
        Sleep(10);
    }
    // The source is sampled independently from the worker. Record the raw
    // value next to the button result so a single spurious release is visible.
    first_down = GetFileAttributesA("first-up") == INVALID_FILE_ATTRIBUTES;
    QueryPerformanceCounter(&t0);
    uint64_t pads[16] = {0};
    List list = {&input, 0, pads};
    CHECK(!(*route)(table, c, &list) && list.count == 3 && pads[0] == 11 &&
          pads[1] == 22 && pads[2] == 33);
    unsigned buttons = 0;
    for (unsigned j = 1; j <= 11; ++j) {
      Digital button = {0};
      Read read = {&input, &button, pads[0], j};
      CHECK(!(*route)(table, d, &read) && button.active == 1);
      if (button.pressed)
        buttons |= 1u << (j - 1);
    }
    Analog sticks[2] = {0};
    for (unsigned j = 0; j < 2; ++j) {
      Read read = {&input, &sticks[j], pads[0], j + 1};
      CHECK(!(*route)(table, a, &read) && sticks[j].active == 1 &&
            sticks[j].mode == 6);
    }
    QueryPerformanceCounter(&t1);
    printf("%u %u %.1f %.1f %.1f %d\n", i, buttons, sticks[0].x, sticks[1].y,
           1000000. * (t1.QuadPart - t0.QuadPart) / frequency.QuadPart, first_down);
    Sleep(6);
  }
  uint64_t after = 0;
  CHECK(!query(GetCurrentProcess(), lib, 1000, &after, 8, NULL) &&
        after == table);
  return 0;
}
