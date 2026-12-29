#include "check.h"
#include <stdio.h>

typedef struct {
  unsigned line, col, start, end;
} Span;
static Span span(CXCursor c) {
  Span s;
  CXSourceRange r = clang_getCursorExtent(c);
  clang_getFileLocation(clang_getRangeStart(r), NULL, &s.line, &s.col,
                        &s.start);
  clang_getFileLocation(clang_getRangeEnd(r), NULL, NULL, NULL, &s.end);
  return s;
}

static void excerpt(const Input *in, Span s, char mark, const char *label) {
  size_t begin = s.start + 1 - s.col, end = begin;
  while (end < in->size && in->source[end] != '\n' && in->source[end] != '\r')
    end++;
  printf("%4u | ", s.line);
  fwrite(in->source + begin, 1, end - begin, stdout);
  printf("\n     | ");
  for (size_t i = begin; i < s.start; i++)
    putchar(in->source[i] == '\t' ? '\t' : ' ');
  if (s.end < end && in->source[s.end] == ';')
    s.end++;
  for (size_t i = s.start; i < s.end && i < end; i++)
    putchar(mark);
  printf(" %s (%u:%u)\n", label, s.line, s.col);
}
void report(const Input *in, CXCursor first, CXCursor second) {
  Span a = span(first), b = span(second);
  if (a.start >= a.end || b.start >= b.end || a.end > b.start ||
      b.end > in->size)
    return;
  printf("warning[identical_branches]: %s\n  --> %s:%u:%u\n",
         clang_getCursorKind(first) == CXCursor_ReturnStmt
             ? "одинаковые выражения в return обеих веток"
             : "ветки имеют одинаковую структуру",
         in->path, b.line, b.col);
  excerpt(in, a, '-', "первая ветка");
  excerpt(in, b, '^', "повтор");
  puts("     = help: Проверьте, должны ли ветки отличаться. Учитывайте "
       "побочные эффекты условия.");
}
