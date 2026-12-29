#include "check.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int usage(void) {
  fprintf(stderr,
          "Использование: cguard check файл.c [-- -Iпуть -Dимя -std=c17]\n");
  return 2;
}

static bool valid_flags(int n, char **args) {
  for (int i = 0; i < n; i++) {
    const char *s = args[i];
    if (!strcmp(s, "-std=c17") || !strcmp(s, "-std=c23"))
      continue;
    if (!strncmp(s, "-I", 2) || !strncmp(s, "-D", 2) || !strncmp(s, "-U", 2)) {
      if (!s[2] && (++i == n || !args[i][0] || args[i][0] == '-'))
        return false;
      continue;
    }
    return false;
  }
  return true;
}

static bool errors(CXTranslationUnit tu) {
  bool failed = false;
  for (unsigned i = 0; i < clang_getNumDiagnostics(tu); i++) {
    CXDiagnostic d = clang_getDiagnostic(tu, i);
    if (clang_getDiagnosticSeverity(d) >= CXDiagnostic_Error) {
      CXString msg =
          clang_formatDiagnostic(d, clang_defaultDiagnosticDisplayOptions());
      fprintf(stderr, "%s\n", clang_getCString(msg));
      clang_disposeString(msg);
      failed = true;
    }
    clang_disposeDiagnostic(d);
  }
  return failed;
}

int main(int argc, char **argv) {
  if (argc < 3 || strcmp(argv[1], "check") || !argv[2][0] ||
      argv[2][0] == '-' || (argc > 3 && (argc == 4 || strcmp(argv[3], "--"))))
    return usage();
#ifdef SIGPIPE
  signal(SIGPIPE, SIG_IGN);
#endif
  const char *path = argv[2];
  if (argc > 3 && !valid_flags(argc - 4, argv + 4))
    return usage();
  const char **args = calloc((size_t)argc, sizeof(*args));
  if (!args)
    return 1;
  int count = 3;
  args[0] = "-x";
  args[1] = "c";
  args[2] = "-std=c17";
  for (int i = 4; i < argc; i++)
    args[count++] = argv[i];
  CXIndex index = clang_createIndex(0, 0);
  if (!index) {
    free(args);
    return 1;
  }
  CXTranslationUnit tu =
      clang_parseTranslationUnit(index, path, args, count, NULL, 0,
                                 CXTranslationUnit_DetailedPreprocessingRecord);
  free(args);
  int result = 1;
  if (!tu)
    fprintf(stderr, "%s: не удалось прочитать или разобрать файл\n", path);
  else {
    if (!errors(tu)) {
      Input in = {.tu = tu, .file = clang_getFile(tu, path), .path = path};
      in.source = clang_getFileContents(tu, in.file, &in.size);
      if (in.source) {
        result = check_branches(&in) ? 0 : 1;
      } else
        fprintf(stderr, "%s: ошибка чтения\n", path);
    }
    clang_disposeTranslationUnit(tu);
  }
  clang_disposeIndex(index);
  if (fflush(stdout) == EOF || ferror(stdout)) {
    fputs("Ошибка записи в stdout\n", stderr);
    return 1;
  }
  return result;
}
