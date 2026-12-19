.PHONY: test test-rec test-layer sync
# Core tests need python3 with numpy and scipy.
test:
	cd test && python3 gen_ref.py
	gcc -O2 -std=c99 -Wall -Wextra -Isrc test/host_test.c src/ep_mk1.c -lm -o test/host_test
	cd test && ./host_test && python3 compare.py
	gcc -O2 -std=c99 -Wall -Wextra -DEP_MK1_LIBM -Isrc test/host_test.c src/ep_mk1.c -lm -o test/host_test_libm
	cd test && ./host_test_libm | tail -2 && python3 compare.py | tail -1
# The firmware layer, with the real SDK headers of this repository.
test-layer:
	gcc -O2 -std=gnu11 -Wall -Wextra -DFM1_HOST_TEST -I../app -I../sdk/include \
	    test/ep_layer_test.c test/ep_layer_unit.c -lm -lpthread -o test/ep_layer_test
	./test/ep_layer_test
# Optional: compare with your own recordings of the real plugin: make test-rec REC=/path/to/wavs
test-rec:
	gcc -O2 -std=c99 -Wall -Wextra -Isrc test/render_cli.c src/ep_mk1.c -lm -o /tmp/render_cli
	python3 test/compare_recordings.py $(REC)
# Regenerate ../app/ep_mk1.[ch] from src/ (6 voices, RAM-resident audio code).
sync:
	./sync_app_core.sh
