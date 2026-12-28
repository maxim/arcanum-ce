#ifndef ARCANUM_GAME_BLACKROOT_H_
#define ARCANUM_GAME_BLACKROOT_H_

#include <stdbool.h>
#include <stddef.h>

void blackroot_repair_guard(void);
bool blackroot_guard_reply(int script, int line, int target, const char* conditions, char* rest, size_t size);
bool blackroot_guards_dead(const char* save_path);

#endif /* ARCANUM_GAME_BLACKROOT_H_ */
