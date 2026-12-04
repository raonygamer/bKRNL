#pragma once

#if defined(BKRNL_STATIC)
#define BKRNL_API
#elif defined(_WIN32)
#if defined(BKRNL_BUILDING)
#define BKRNL_API __declspec(dllexport)
#else
#define BKRNL_API __declspec(dllimport)
#endif
#else
#define BKRNL_API __attribute__((visibility("default")))
#endif
