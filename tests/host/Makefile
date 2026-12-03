CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic
CPPFLAGS = -I../../src/core -I../../src/qnx
OUT = ../../build/host
CORE = $(wildcard ../../src/core/*.c)
HEADERS = $(wildcard ../../src/core/*.h ../../src/qnx/transport.h)
FAKE = $(wildcard fake_device*.c)
PACKAGES = proto stream transport play prepare cap mixer target listen
.PHONY: test foundation packages check-chime
test: foundation packages check-chime

check-chime: $(OUT)/test_chime
	@$<

$(OUT)/test_chime: test_chime.c ../../src/chime/chime.c ../../src/chime/chime.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -I../../src/chime $(filter %.c,$^) -lm -o $@

foundation: $(OUT)/test_foundation
	@$<

packages: $(addprefix $(OUT)/test_,$(PACKAGES))
	@rc=0; for program in $^; do $$program || rc=1; done; exit $$rc

check-%: $(OUT)/test_%
	@$<

$(OUT)/test_play: ../../src/qnx/pcm_play.c
$(OUT)/test_cap: ../../src/qnx/card.c ../../src/qnx/pcm_cap.c

$(OUT)/test_prepare: test_prepare.c stubs/snd/audio_driver.h check.h ../../src/qnx/pcm_play.c $(CORE) $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -Istubs -pthread -ffunction-sections -fdata-sections \
		$< $(CORE) -Wl,--gc-sections -o $@

$(OUT)/test_%: test_%.c check.h $(CORE) $(FAKE) $(HEADERS) $(wildcard fake_device*.h)
	@mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(CORE) $(FAKE) -o $@
