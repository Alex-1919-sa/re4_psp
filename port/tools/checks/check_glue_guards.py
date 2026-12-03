#!/usr/bin/env python3
"""Host checks for the actual DVD FST parser and allocation-failure cleanup."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]


def function(source: str, signature: str) -> str:
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 0
    for i in range(brace, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start : i + 1]
    raise ValueError(f"unterminated {signature}")


dvd = (ROOT / "port/glue/dvd.c").read_text()
pieces = [
    function(dvd, "static int valid_fst("),
    function(dvd, "static int build_names("),
]

harness = r'''
#include <stdint.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8;
typedef unsigned int u32;
typedef long long s64;
static void *sys_malloc(size_t n) { return malloc(n); }
static void sys_free(void *p) { free(p); }
static int fail_at = -1, alloc_n, bad_free, live_n;
static void *live[64];
static void *test_malloc(size_t n) {
    if (fail_at >= 0 && alloc_n++ == fail_at) return 0;
    void *p = sys_malloc(n);
    if (p) live[live_n++] = p;
    return p;
}
static void test_free(void *p) {
    if (!p) return;
    int i;
    for (i = 0; i < live_n && live[i] != p; i++) {}
    if (i == live_n) { bad_free = 1; return; }
    live[i] = live[--live_n];
    sys_free(p);
}
#define malloc test_malloc
#define free test_free
static u32 be32(const u8 *p) { return (u32)p[0]<<24 | (u32)p[1]<<16 | (u32)p[2]<<8 | p[3]; }
'''
harness += "\n".join(pieces)
harness += r'''
#undef malloc
#undef free
static void put32(u8 *p, u32 x) { p[0]=x>>24; p[1]=x>>16; p[2]=x>>8; p[3]=x; }
static void release_names(char **names, u32 n) { for (u32 i=1;i<n;i++) test_free(names[i]); }
static void fst_make(u8 *b, u32 n, u32 dir_next) {
    memset(b, 0, 128); put32(b+8,n);
    u8 *d=b+12; d[0]=1; put32(d,0x01000001); put32(d+8,dir_next);
    put32(b+24,8); put32(b+36,10); if (n>4) put32(b+48,12);
    u32 str=n*12; b[str+1]='f'; b[str+2]='o'; b[str+3]='l'; b[str+4]='d'; b[str+5]='e'; b[str+6]='r';
    b[str+8]='x'; b[str+10]='y'; b[str+12]='z';
}
int main(void) {
    u8 b[128]; u32 n=0; char *names[8]={0};
    fst_make(b,4,3);
    if (!valid_fst(b,96,&n) || n!=4) return 1;
    names[0]="";
    if (!build_names(b,names,1,4,"",48) || strcmp(names[2],"folder/x")) return 2;
    release_names(names,n); if (live_n || bad_free) return 3;

    fst_make(b,5,5); memset(names,0,sizeof names); names[0]="";
    if (!valid_fst(b,128,&n) || build_names(b,names,1,4,"",60) || names[1]!=0) return 4;
    release_names(names,n); if (live_n || bad_free) return 5;

    fst_make(b,4,3); memset(names,0,sizeof names); names[0]=""; fail_at=1; alloc_n=0;
    if (build_names(b,names,1,4,"",48) || names[1]!=0) return 6;
    release_names(names,4); if (live_n || bad_free) return 7;

    puts("DVD parser and cleanup checks passed");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="re4-glue-check-") as td:
    cfile = Path(td) / "check.c"
    binary = Path(td) / "check"
    cfile.write_text(harness)
    subprocess.run(["cc", "-std=c99", "-Wall", "-Werror", str(cfile), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
