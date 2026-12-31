#pragma once

/** \file
 * Runs a function on a thread whose stack has a certain size. */

#include <cstddef>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#endif

/** False if the thread can't be made. */
template <typename F> bool run_on_small_stack(size_t bytes, F &function)
{
#ifdef _WIN32
  /* Without this flag the size would only say how much is there at the start. */
  const auto body = [](void *data) -> unsigned {
    (*static_cast<F *>(data))();
    return 0;
  };
  const HANDLE thread = HANDLE(_beginthreadex(nullptr,
                                              unsigned(bytes),
                                              static_cast<_beginthreadex_proc_type>(body),
                                              &function,
                                              STACK_SIZE_PARAM_IS_A_RESERVATION,
                                              nullptr));
  if (!thread) {
    return false;
  }
  WaitForSingleObject(thread, INFINITE);
  CloseHandle(thread);
  return true;
#else
  const auto body = [](void *data) -> void * {
    (*static_cast<F *>(data))();
    return nullptr;
  };
  pthread_attr_t attributes;
  pthread_t thread;
  pthread_attr_init(&attributes);
  const bool made =
      pthread_attr_setstacksize(&attributes, bytes) == 0 && pthread_create(&thread, &attributes, body, &function) == 0;
  pthread_attr_destroy(&attributes);
  return made && pthread_join(thread, nullptr) == 0;
#endif
}
