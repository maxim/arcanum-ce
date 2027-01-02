#ifndef ARCANUM_GAME_CAMPAIGN_FIXES_H_
#define ARCANUM_GAME_CAMPAIGN_FIXES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool campaign_raise_script_misplaced(int64_t obj);
bool campaign_king_rises(int64_t obj);
void campaign_unmark_king(void);
void campaign_ending_slide(int slide, char* bmp_path, size_t bmp_path_size, char* speech_path, size_t speech_path_size);

#endif /* ARCANUM_GAME_CAMPAIGN_FIXES_H_ */
