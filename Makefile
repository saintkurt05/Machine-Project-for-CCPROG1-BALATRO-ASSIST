CC     = gcc
CFLAGS = -Wall -std=c99

all: balatro_assist

balatro_assist: balatro_assist_v2.c interface.c ui.c ui.h
	$(CC) $(CFLAGS) balatro_assist_v2.c -o balatro_assist

tests/test_engine: tests/test_engine.c balatro_assist_v2.c interface.c ui.c ui.h
	$(CC) $(CFLAGS) tests/test_engine.c -o tests/test_engine

# Scoring-engine unit tests, then the terminal (pty) tests. The second needs: pip install pyte
test: balatro_assist tests/test_engine
	./tests/test_engine
	python3 tests/ui_test.py

clean:
	rm -f balatro_assist tests/test_engine

.PHONY: all test clean
