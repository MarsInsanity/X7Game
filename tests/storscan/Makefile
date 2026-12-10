# host tests for the storage scanner; the source lives in the frontend.
# SRC is derived from this Makefile's location (tests/storscan -> repo ->
# frontend src); override on the command line for another checkout:
#   make SRC=/path/to/frontend/src run
SRC ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../br2-external/package/x7-frontend/src)
# the repository: the Storage pages' scenarios live there (this directory
# is copied elsewhere by tests/run.sh). X7_REPO when given (SRC may be a
# copy outside any repository: X7_SRC), else the repository of SRC
REPO ?= $(if $(X7_REPO),$(X7_REPO),$(abspath $(SRC)/../../../..))
CC ?= cc
CFLAGS = -std=gnu11 -Wall -Wextra -Werror -g -O1 \
	-fsanitize=address,undefined -fno-omit-frame-pointer -I$(SRC)
LDFLAGS = -fsanitize=address,undefined

test_storscan: test_storscan.c $(SRC)/storscan.c $(SRC)/storscan.h
	$(CC) $(CFLAGS) -o $@ test_storscan.c $(SRC)/storscan.c $(LDFLAGS)

# the scanner, then the Storage pages over it (the frontend's test build)
run: unit scenario

unit: test_storscan
	./test_storscan

scenario:
	@if [ -f "$(REPO)/tests/storscan/reopen.sh" ]; then \
		X7_SRC="$(SRC)" bash "$(REPO)/tests/storscan/reopen.sh"; \
	else \
		echo "SKIP: no $(REPO)/tests/storscan/reopen.sh"; \
	fi
	@if [ -f "$(REPO)/tests/storscan/gone.sh" ]; then \
		X7_SRC="$(SRC)" bash "$(REPO)/tests/storscan/gone.sh"; \
	else \
		echo "SKIP: no $(REPO)/tests/storscan/gone.sh"; \
	fi

clean:
	rm -f test_storscan

.PHONY: run unit scenario clean
