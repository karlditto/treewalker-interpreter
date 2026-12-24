cfile=*.c
program=ditto
.PHONY: debug release
debug:${cfile}
	gcc -Wall -Wextra -Wconversion -ggdb -pg -no-pie -fno-builtin -fsanitize=address,leak,undefined -o ${program} $^ -lreadline
release:${cfile}
	gcc -Wall -Wextra -Wconversion -o ${program} $^ -lreadline
