#ifndef ARCANUM_GAME_SAVE_TRANSACTION_H_
#define ARCANUM_GAME_SAVE_TRANSACTION_H_

#include <stdbool.h>

struct TigFileList;
void save_transaction_select_labels(struct TigFileList* list);

// Private save staging, in the same repository/filesystem as the live slots.
#define SAVE_TRANSACTION_DIR "save\\ce-save-transaction"
#define SAVE_TRANSACTION_STAGE SAVE_TRANSACTION_DIR "\\new"

// Removes the save with this label, such as "Slot0001Crash Site", and
// whatever other labels it has. False if it's still there.
bool save_transaction_delete(const char* label);

bool save_transaction_begin(void);
bool save_transaction_commit(const char* name, const char* description);
bool save_transaction_recover(void);

// "Slot" and the lowest free number, for a new save. False if there's none.
bool save_transaction_free_slot(char name[9]);

#endif
