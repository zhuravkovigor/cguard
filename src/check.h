#pragma once
#include <clang-c/Index.h>

typedef struct {
  CXTranslationUnit tu;
  CXFile file;
  const char *path;
  const char *source;
  size_t size;
} Input;

bool check_branches(Input *input);
void report(const Input *input, CXCursor first, CXCursor second);
