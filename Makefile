# make        يبني البرنامج (compiler)
# make test   يبنيه ويشغّل الـ 22 اختبار
# من غير make:   cc -o compiler src/*.c

CC     = cc
CFLAGS = -Wall -Wextra -O2

compiler: src/*.c src/compiler.h
	$(CC) $(CFLAGS) -o compiler src/*.c

test: compiler
	./compiler --test

.PHONY: test
