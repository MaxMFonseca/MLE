// The engine only uses single frames. The functions for whole files need memory in a way that is no C++, so they get none.
#define QOA_MALLOC(size) nullptr
#define QOA_FREE(memory) ((void)0)

#define QOA_NO_STDIO
#define QOA_IMPLEMENTATION
#include <qoa.h>
