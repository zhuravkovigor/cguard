#!/bin/sh
set -eu
bin=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
run() {
 expected=$1
 shift
 status=0
 "$bin" "$@" >"$tmp/out" 2>"$tmp/err" || status=$?
 if [ "$status" != "$expected" ]; then cat "$tmp/err"; exit 1; fi
 if [ "$expected" = 0 ]; then test ! -s "$tmp/err"
 else test -s "$tmp/err" && test ! -s "$tmp/out" || exit 1
 fi
}
one() {
 run 0 check "$@"
 test "$(grep -Fc 'warning[identical_branches]' "$tmp/out")" = 1
 grep -q 'Проверьте' "$tmp/out"
}
file=$tmp/test.c
cp examples/port.c "$file"
one "$file"
grep -Fq "$file:6:9" "$tmp/out"
grep -Fq 'первая ветка (4:9)' "$tmp/out"
grep -Fq 'повтор (6:9)' "$tmp/out"
cmp examples/port.c "$file"
for body in 'return /* comment */ 80; else return  80;' 'return 0x50; else return 80;' 'return x+1; else return x+1;' '{ x = -y; return x; } else { x = -y; return x; }'; do
 echo "int f(int x,int y){if(x) $body}" > "$file"
 one "$file"
done
echo 'int g(void); int f(void){if(g()) return 1; else return 1;}' > "$file"
one "$file"
grep -q 'побочные эффекты' "$tmp/out"
for body in 'return 80; else return 443;' 'return x+1; else return x-1;' 'return x; else return y;' 'return x++; else return ++x;' 'return 1;' '{} else {}' '; else ;' 'RET else return 1;' 'return 1; else RET' 'return N; else return 1;' 'return 1; else return N;' 'return 1u; else return 1;' 'return sizeof(x); else return sizeof(x);'; do
 printf '#define RET return 1;\n#define N 1\nint f(int x,int y){if(x) %s return 0;}\n' "$body" > "$file"
 run 0 check "$file"
 if [ -s "$tmp/out" ];then echo "$body";cat "$tmp/out";exit 1;fi
done
echo 'static int h(int x){if(x)return 1;else return 1;}' > "$tmp/local.h"
printf '#include <local.h>\n#ifdef ENABLE\n' > "$file"
cat examples/port.c >> "$file"
echo '#endif' >> "$file"
one "$file" -- -I "$tmp" -DENABLE -std=c23
echo 'int bad = ;' >> "$file"
run 1 check "$file" -- "-I$tmp" -DENABLE
grep -q 'error:' "$tmp/err"
run 1 check "$tmp/absent.c"
run 2
run 2 check "$file" another.c
run 2 check "$file" -- -I
run 2 check "$file" -- -o

# A branch from a header must never be rendered against the main file.
echo 'return 80;' > "$tmp/body.h"
for body in 'if(x)\n#include "body.h"\nelse return 80;' 'if(x)return 80;else\n#include "body.h"' 'if(x){\n#include "body.h"\n}else{return 80;}'; do
 printf 'int f(int x){\n%b\n}\n' "$body" > "$file"
 run 0 check "$file"
 test ! -s "$tmp/out"
done

printf '#define NAME f\nint NAME(volatile int x){if(x)return x;else return x;}\n' > "$file"
one "$file"
grep -Fq 'одинаковые выражения в return' "$tmp/out"

# Exercise lookups before, inside and after a large set of expansions.
{
 echo '#define N 1'
 echo 'int f(int x){if(x==0)return 0;else return 0;}'
 echo 'int g(int x){'
 i=0
 while [ "$i" -lt 256 ]; do
  echo "if(x==$i)return N;else return 1;"
  i=$((i+1))
 done
 echo 'if(N+x)return 2;else return 2;}'
} > "$file"
run 0 check "$file"
test "$(grep -Fc 'warning[identical_branches]' "$tmp/out")" = 2
grep -Fq "$file:2:" "$tmp/out"
grep -Fq "$file:260:" "$tmp/out"

if [ -c /dev/full ]; then
 status=0
 "$bin" check examples/port.c >/dev/full 2>"$tmp/err" || status=$?
 test "$status" = 1
 grep -Fq 'stdout' "$tmp/err"
fi
echo OK
