# `make test`  run the shared cases against the typing core, on this machine

test:
	cc -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined test.c -o test && ./test ../cases.txt

.PHONY: test
