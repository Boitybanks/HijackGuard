# HijackGuard build (BUILD_BRIEF section 13)
#
#   make host-test   build + unit tests + replay every scenario (CI gate)
#   make sanitize    the same under AddressSanitizer + UBSan
#   make coverage    line coverage of the domain core (gcov)
#   make demo-json   record each scenario as JSON lines for the dashboard
#   make dashboard   run the car on this PC: open http://localhost:8080
#   make qnx         cross-compile the QNX processes with qcc (needs SDP 8.0)
#   make clean

CC      ?= gcc
OPT     ?= -O2
BUILD   ?= build/host

WARN    := -Wall -Wextra -Werror -Wpedantic -Wshadow -Wstrict-prototypes \
           -Wmissing-prototypes -Wcast-qual -Wformat=2 -Wundef \
           -Wdouble-promotion -Wnull-dereference
INC     := -Iinclude -Isrc/domain -Isrc/sim -Isrc/app
CFLAGS  += -std=c11 $(WARN) $(OPT) $(INC) -D_POSIX_C_SOURCE=200809L
LDLIBS  += -lm

DOMAIN_SRC := $(wildcard src/domain/*.c)
SIM_SRC    := $(wildcard src/sim/*.c)
APP_SRC    := $(wildcard src/app/*.c)
CORE_SRC   := $(DOMAIN_SRC) $(SIM_SRC) $(APP_SRC)
CORE_OBJ   := $(patsubst %.c,$(BUILD)/%.o,$(CORE_SRC))
CORE_LIB   := $(BUILD)/libhgcore.a

TEST_SRC   := $(wildcard tests/*.c)
TEST_OBJ   := $(patsubst %.c,$(BUILD)/%.o,$(TEST_SRC))
TEST_BIN   := $(BUILD)/hg_tests
REPLAY     := $(BUILD)/hg_replay
HOSTD      := $(BUILD)/hg_hostd
SCENARIOS  := $(sort $(wildcard scenarios/*.scn))

.PHONY: all host-test test replay recorder-test sanitize coverage demo-json dashboard qnx clean \
        print-%

all: $(REPLAY) $(TEST_BIN) $(HOSTD)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(CORE_LIB): $(CORE_OBJ)
	$(AR) rcs $@ $^

$(REPLAY): $(BUILD)/tools/hg_replay.o $(CORE_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(TEST_BIN): $(TEST_OBJ) $(CORE_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(HOSTD): $(BUILD)/src/posix/hg_hostd.o $(CORE_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -lpthread -o $@

test: $(TEST_BIN)
	$(TEST_BIN)

replay: $(REPLAY)
	$(REPLAY) --quiet $(SCENARIOS)

host-test: test replay recorder-test

recorder-test:
	python3 tests/test_recorder.py

sanitize:
	$(MAKE) BUILD=build/asan OPT="-O1 -g -fsanitize=address,undefined \
	  -fno-omit-frame-pointer -fno-sanitize-recover=all" \
	  LDFLAGS="-fsanitize=address,undefined" host-test

coverage:
	$(MAKE) BUILD=build/cov OPT="-O0 -g --coverage" LDFLAGS="--coverage" \
	  host-test
	@mkdir -p coverage
	gcov -o build/cov/src/domain src/domain/*.c > coverage/summary.txt
	@grep -A1 "File 'src/domain" coverage/summary.txt | grep -v -- -- || true
	@mv -f *.gcov coverage/ 2>/dev/null || true

demo-json: $(REPLAY)
	@mkdir -p host/dashboard/demo
	@for s in $(SCENARIOS); do \
	  n=$$(basename $$s .scn); \
	  $(REPLAY) --json $$s > host/dashboard/demo/$$n.jsonl || exit 1; \
	  echo "recorded host/dashboard/demo/$$n.jsonl"; \
	done

dashboard: $(HOSTD)
	$(HOSTD) -p 8080

# ---- QNX (needs QNX SDP 8.0: source ~/qnx800/qnxsdp-env.sh first) -------
QCC      ?= qcc
QARCH    ?= gcc_ntox86_64
QBUILD   := build/qnx
QCFLAGS  := -V$(QARCH) -std=c11 $(WARN) -O2 $(INC) -Isrc/qnx \
            -D_QNX_SOURCE
QNX_PROCS := hg_core hg_panic hg_gateway hg_sim hg_alert hg_bench
QNX_CORE  := $(CORE_SRC) src/qnx/hg_ipc.c

qnx:
	@command -v $(QCC) >/dev/null || { \
	  echo "qcc not found: run 'source ~/qnx800/qnxsdp-env.sh' first"; exit 1; }
	@mkdir -p $(QBUILD)
	@for p in $(QNX_PROCS); do \
	  if [ -f src/qnx/$$p.c ]; then \
	    echo "  QCC $$p"; \
	    $(QCC) $(QCFLAGS) src/qnx/$$p.c $(QNX_CORE) -o $(QBUILD)/$$p \
	      -lm $$( [ $$p = hg_gateway ] && echo -lsocket ) || exit 1; \
	  fi; \
	done

clean:
	rm -rf build coverage

print-%:
	@echo $($*)

-include $(CORE_OBJ:.o=.d) $(TEST_OBJ:.o=.d)
