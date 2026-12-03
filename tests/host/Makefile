CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic
CPPFLAGS = -I../../src/core -I../../src/qnx
OUT = ../../build/host
CORE = $(wildcard ../../src/core/*.c)
HEADERS = $(wildcard ../../src/core/*.h ../../src/qnx/transport.h)
FAKE = $(wildcard fake_device*.c)
PACKAGES = proto stream transport play cap mixer target listen
.PHONY: test foundation packages
test: foundation packages

foundation: $(OUT)/test_foundation
	@$<

packages: $(addprefix $(OUT)/test_,$(PACKAGES))
	@rc=0; for program in $^; do $$program || rc=1; done; exit $$rc

check-%: $(OUT)/test_%
	@$<

$(OUT)/test_play: ../../src/qnx/pcm_play.c
$(OUT)/test_cap: ../../src/qnx/card.c ../../src/qnx/pcm_cap.c

$(OUT)/test_%: test_%.c check.h $(CORE) $(FAKE) $(HEADERS) $(wildcard fake_device*.h)
	@mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(FAKE) -o $@
