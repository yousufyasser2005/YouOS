#!/usr/bin/env python3
"""The syscall numbers: kernel header, user header and the kernel's table must agree."""
import re, sys

def defines(path):
    return {k: int(v) for k, v in re.findall(r'^#define (SYS_\w+)\s+(\d+)', open(path, encoding='latin-1').read(), re.M)}

kern, user = defines('include/kernel/syscall.h'), defines('user/lib/syscall.h')
src = open('kernel/arch/x86_64/syscall.c', encoding='latin-1').read()
count = int(re.search(r'#define SYSCALL_COUNT\s+(\d+)', open('include/kernel/syscall.h', encoding='latin-1').read()).group(1))
body = src.split('static syscall_fn_t syscall_table[SYSCALL_COUNT] = {', 1)[1].split('};', 1)[0]
entries = [x.strip() for x in body.split(',') if x.strip()]
table = re.findall(r'\[(SYS_\w+)\s*\]\s*=\s*(sys_\w+)', body)
# handlers whose name is not the number's name in lower case
OTHER = {'SYS_PROCCOUNT': 'sys_procinfo'}

errors = []
if len(table) != len(entries): errors.append('a table entry is positional or malformed')
if sorted(kern.values()) != list(range(count)): errors.append('kernel numbers are not exactly 0..SYSCALL_COUNT-1')
if sorted(n for n, _ in table) != sorted(kern): errors.append('table and header differ: %s' % sorted(set(kern) ^ {n for n, _ in table}))
if len({n for n, _ in table}) != len(table): errors.append('a number appears twice in the table')
for n, f in table:
    want = OTHER.get(n, 'sys_' + n[4:].lower())
    if f != want: errors.append('%s points at %s, expected %s' % (n, f, want))
for n, v in user.items():
    if kern.get(n) != v: errors.append('user header: %s is %d, kernel has %s' % (n, v, kern.get(n)))
for e in errors: print('FAIL', e)
sys.exit(1 if errors else 0)
