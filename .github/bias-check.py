import json, os, subprocess, sys, time, urllib.request

exe, port, bad = os.path.abspath(sys.argv[1]), 18778, 0

def run(*extra):
    log = open('server.log', 'w')
    p = subprocess.Popen([exe, '-m', 'tiny.gguf', '--port', str(port), '-c', '512', '-np', '1', *extra], stdout=log, stderr=log)
    try:
        for _ in range(300):
            if p.poll() is not None:
                return p.returncode
            try:
                urllib.request.urlopen(f'http://127.0.0.1:{port}/health', timeout=2)
                break
            except Exception:
                time.sleep(0.2)
        body = json.dumps(dict(prompt='Once upon a time', n_predict=32, temperature=0, ignore_eos=True, return_tokens=True)).encode()
        r = urllib.request.Request(f'http://127.0.0.1:{port}/completion', body, {'Content-Type': 'application/json'})
        return json.load(urllib.request.urlopen(r, timeout=60))['tokens']
    finally:
        p.kill()
        p.wait()

def check(name, ok):
    global bad
    bad += not ok
    print('ok  ' if ok else 'FAIL', name, flush=True)

base = run()
ban = sorted(set(base))
check('baseline answers', len(base) == 32)
for nl in ('\n', '\r\n'):
    name = 'ban list é.txt'
    with open(name, 'w', newline='', encoding='utf-8') as f:
        f.write(nl.join(['# ban', ''] + [f'{t}-inf' for t in ban]))
    got = run('--logit-bias-file', name)
    check(f'no banned token, line end {nl!r}, non-ASCII file name', isinstance(got, list) and not set(got) & set(ban))
    check('same tokens as repeated --logit-bias', got == run(*[x for t in ban for x in ('--logit-bias', f'{t}-inf')]))
with open('bad.txt', 'w') as f:
    f.write('5-1\noops\n')
r = run('--logit-bias-file', 'bad.txt')
check(f'bad line stops the server, exit {r}', isinstance(r, int) and r != 0)
check('message names the line', 'bad.txt:2' in open('server.log', errors='replace').read())
r = run('--logit-bias-file', 'nope.txt')
check(f'missing file stops the server, exit {r}', isinstance(r, int) and r != 0)
sys.exit(bad)
