#pragma once
#include <unistd.h>
#include <cstdio>
#define _access access
#define _unlink unlink
#define _close close
#define _read read
#define _write write
#define _commit fsync