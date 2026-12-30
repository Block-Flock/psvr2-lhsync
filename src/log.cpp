// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Prints what the sync logs. Leave this file out inside of Monado, which has its own u_log.
 */
#include "util/u_logging.h"
#include <cstdarg>
#include <cstdio>

extern "C" void
u_log(const char *, int, const char *, enum u_logging_level, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
}
