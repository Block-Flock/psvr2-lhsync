// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
//! @file @brief Notes what it is asked to do, in place of SteamVR's own.
#include <cstdio>
#include <cstdlib>

int
main(int argc, char **argv)
{
	FILE *f = fopen(getenv("VRPATHREG_CALLS"), "a");
	fprintf(f, "%s|%s\n", argc > 1 ? argv[1] : "", argc > 2 ? argv[2] : "");
	fclose(f);
	return 0;
}
