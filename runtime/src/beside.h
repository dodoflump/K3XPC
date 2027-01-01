// The second and third thread of Killzone 3's geometry job (beside.cpp, runtime/include/kz/spu_halves.h).
#pragma once
#include "spurs.h"
struct Second { bool mine = false; SpuThread& on; Second(SpuThread& t, Worker& me, bool wanted); ~Second(); }; // while it lives, the program that starts on `t` may give parts of its work away
