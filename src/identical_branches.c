#include "check.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
  CXCursor items[16];
  unsigned count;
} Children;
static enum CXChildVisitResult collect(CXCursor c, CXCursor parent,
                                       CXClientData data) {
  (void)parent;
  Children *list = data;
  if (list->count == 16)
    return CXChildVisit_Break;
  list->items[list->count++] = c;
  return CXChildVisit_Continue;
}

static bool equal(CXCursor a, CXCursor b, unsigned depth) {
  enum CXCursorKind kind = clang_getCursorKind(a);
  if (!depth || kind != clang_getCursorKind(b))
    return false;
  Children x = {0}, y = {0};
  if (clang_visitChildren(a, collect, &x) ||
      clang_visitChildren(b, collect, &y) || x.count != y.count)
    return false;
  if (clang_isExpression(kind) &&
      !clang_equalTypes(clang_getCursorType(a), clang_getCursorType(b)))
    return false;
  switch (kind) {
  case CXCursor_CompoundStmt:
    if (!x.count)
      return false;
    break;
  case CXCursor_UnexposedExpr:
    // Only transparent wrappers such as implicit lvalue conversions.
    if (x.count != 1 ||
        !clang_equalRanges(clang_getCursorExtent(a),
                           clang_getCursorExtent(x.items[0])) ||
        !clang_equalRanges(clang_getCursorExtent(b),
                           clang_getCursorExtent(y.items[0])))
      return false;
    [[fallthrough]];
  case CXCursor_ParenExpr:
    if (x.count != 1 || !clang_isExpression(clang_getCursorKind(x.items[0])))
      return false;
    break;
  case CXCursor_DeclRefExpr: {
    CXCursor ref = clang_getCursorReferenced(a);
    return !x.count && !clang_Cursor_isNull(ref) &&
           clang_equalCursors(ref, clang_getCursorReferenced(b));
  }
  case CXCursor_BinaryOperator:
    if (x.count != 2 ||
        clang_getCursorBinaryOperatorKind(a) == CXBinaryOperator_Invalid ||
        clang_getCursorBinaryOperatorKind(a) !=
            clang_getCursorBinaryOperatorKind(b))
      return false;
    break;
  case CXCursor_UnaryOperator:
    if (x.count != 1 ||
        clang_getCursorUnaryOperatorKind(a) == CXUnaryOperator_Invalid ||
        clang_getCursorUnaryOperatorKind(a) !=
            clang_getCursorUnaryOperatorKind(b))
      return false;
    break;
  case CXCursor_ReturnStmt:
    if (x.count != 1)
      return false;
    break;
  case CXCursor_IntegerLiteral: {
    if (x.count || clang_Type_getSizeOf(clang_getCursorType(a)) <= 0 ||
        clang_Type_getSizeOf(clang_getCursorType(a)) > 8)
      return false;
    CXEvalResult l = clang_Cursor_Evaluate(a), r = clang_Cursor_Evaluate(b);
    bool same =
        l && r && clang_EvalResult_getKind(l) == CXEval_Int &&
        clang_EvalResult_getKind(r) == CXEval_Int &&
        clang_EvalResult_getAsUnsigned(l) == clang_EvalResult_getAsUnsigned(r);
    if (l)
      clang_EvalResult_dispose(l);
    if (r)
      clang_EvalResult_dispose(r);
    return same;
  }
  default:
    return false;
  }
  for (unsigned i = 0; i < x.count; i++)
    if (!equal(x.items[i], y.items[i], depth - 1))
      return false;
  return true;
}

typedef struct {
  Input *input;
  unsigned *offsets;
  size_t count, capacity;
} Scan;

static unsigned offset(CXSourceLocation loc) {
  unsigned pos;
  clang_getExpansionLocation(loc, NULL, NULL, NULL, &pos);
  return pos;
}

// Index macro expansions and includes, even inside compound statements.
static enum CXChildVisitResult record(CXCursor c, CXCursor parent,
                                      CXClientData data) {
  (void)parent;
  Scan *scan = data;
  if ((clang_getCursorKind(c) == CXCursor_MacroExpansion ||
       clang_getCursorKind(c) == CXCursor_InclusionDirective) &&
      clang_Location_isFromMainFile(clang_getCursorLocation(c))) {
    if (scan->count == scan->capacity) {
      size_t cap = scan->capacity ? scan->capacity * 2 : 32;
      unsigned *tmp = realloc(scan->offsets, cap * sizeof(*tmp));
      if (!tmp)
        return CXChildVisit_Break;
      scan->offsets = tmp;
      scan->capacity = cap;
    }
    scan->offsets[scan->count++] = offset(clang_getCursorLocation(c));
  }
  return CXChildVisit_Continue;
}

static int compare_offsets(const void *a, const void *b) {
  unsigned x = *(const unsigned *)a, y = *(const unsigned *)b;
  return (x > y) - (x < y);
}

// Find the first recorded position at or after start.
static bool intersects(const Scan *scan, unsigned start, unsigned end) {
  size_t lo = 0, hi = scan->count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (scan->offsets[mid] < start)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo < scan->count && scan->offsets[lo] < end;
}

static bool local_branch(CXCursor branch) {
  CXSourceRange range = clang_getCursorExtent(branch);
  return clang_Location_isFromMainFile(clang_getRangeStart(range)) &&
         clang_Location_isFromMainFile(clang_getRangeEnd(range));
}

static enum CXChildVisitResult inspect(CXCursor c, CXCursor parent,
                                       CXClientData data) {
  (void)parent;
  Scan *scan = data;
  // A macro-expanded function name can still have a handwritten body.
  CXFile file;
  clang_getExpansionLocation(clang_getCursorLocation(c), &file, NULL, NULL,
                             NULL);
  if (!file || !clang_File_isEqual(file, scan->input->file))
    return CXChildVisit_Continue;
  if (clang_getCursorKind(c) == CXCursor_IfStmt &&
      clang_Location_isFromMainFile(clang_getCursorLocation(c))) {
    Children list = {0};
    if (!clang_visitChildren(c, collect, &list) && list.count == 3 &&
        local_branch(list.items[1]) && local_branch(list.items[2]) &&
        !intersects(
            scan,
            offset(clang_getRangeStart(clang_getCursorExtent(list.items[1]))),
            offset(clang_getRangeEnd(clang_getCursorExtent(list.items[2])))) &&
        equal(list.items[1], list.items[2], 64))
      report(scan->input, list.items[1], list.items[2]);
  }
  return CXChildVisit_Recurse;
}
bool check_branches(Input *in) {
  Scan scan = {.input = in};
  CXCursor root = clang_getTranslationUnitCursor(in->tu);
  bool ok = !clang_visitChildren(root, record, &scan);
  if (ok) {
    if (scan.count > 1)
      qsort(scan.offsets, scan.count, sizeof(*scan.offsets), compare_offsets);
    clang_visitChildren(root, inspect, &scan);
  } else
    fputs("Недостаточно памяти для анализа\n", stderr);
  free(scan.offsets);
  return ok;
}
