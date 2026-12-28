// The console has no file picker. Each dialog reports an error, which the
// callers already handle.
#include <nfd.h>

static const char *const unavailable = "The PS5 has no file picker.";

nfdresult_t NFD_Init(void) { return NFD_OKAY; }
void NFD_Quit(void) {}
const char *NFD_GetError(void) { return unavailable; }

nfdresult_t NFD_OpenDialogN(nfdnchar_t **path, const nfdnfilteritem_t *filters, nfdfiltersize_t count,
                            const nfdnchar_t *folder) {
    return NFD_ERROR;
}
nfdresult_t NFD_OpenDialogU8(nfdu8char_t **path, const nfdu8filteritem_t *filters, nfdfiltersize_t count,
                             const nfdu8char_t *folder) {
    return NFD_ERROR;
}
nfdresult_t NFD_OpenDialogMultipleN(const nfdpathset_t **paths, const nfdnfilteritem_t *filters,
                                    nfdfiltersize_t count, const nfdnchar_t *folder) {
    return NFD_ERROR;
}
nfdresult_t NFD_SaveDialogN(nfdnchar_t **path, const nfdnfilteritem_t *filters, nfdfiltersize_t count,
                            const nfdnchar_t *folder, const nfdnchar_t *name) {
    return NFD_ERROR;
}
nfdresult_t NFD_PickFolderN(nfdnchar_t **path, const nfdnchar_t *folder) { return NFD_ERROR; }

void NFD_FreePathN(nfdnchar_t *path) {}
void NFD_FreePathU8(nfdu8char_t *path) {}
nfdresult_t NFD_PathSet_GetCount(const nfdpathset_t *paths, nfdpathsetsize_t *count) { return NFD_ERROR; }
nfdresult_t NFD_PathSet_GetPathN(const nfdpathset_t *paths, nfdpathsetsize_t index, nfdnchar_t **path) {
    return NFD_ERROR;
}
void NFD_PathSet_Free(const nfdpathset_t *paths) {}
