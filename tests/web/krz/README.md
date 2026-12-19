# KRZ compatibility smoke test

Use a Release build, Python 3, Node with playwright-core, and Chrome with JSPI.
Run from the repository root with an unused path for the generated archive.

```sh
python3 tests/web/krz/fixture.py /tmp/krz-smoke.xp3
python3 coi-server.py out/web/release --xp3 /tmp/krz-smoke.xp3
```

In another terminal, run the following command. Pass the server URL with its XP3
query as the first argument if the port or hostname differs.

```sh
node tests/web/krz/smoke.cjs
```

The test creates a fresh browser context per combination. It checks the KRZ `in` operator in source and compiled form. It writes
krz-smoke.json and membership.bin
in the game's virtual save directory and deliberately requests missing resources,
members and plugins. Expect four PASS lines. Stop the server after the test.
