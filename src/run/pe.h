#ifndef KANKA_PE_H
#define KANKA_PE_H
#include <stdbool.h>
typedef enum { PE_WIN64, PE_WIN32, PE_ARM, PE_DOS, PE_LIBRARY, PE_DRIVER, PE_EFI, PE_BROKEN, PE_NOT, PE_NOREAD } PeKind;
typedef struct { PeKind kind; bool console, dotnet; } PeInfo;
PeInfo pe_check(const char *path);
#endif
