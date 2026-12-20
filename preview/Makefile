# Draws every screen on this computer: make LVGL=/path/to/lvgl
LVGL ?= ../lvgl
FW := ../firmware

out/all.png: obj/preview topng.py
	@mkdir -p out && rm -f out/*.ppm
	./obj/preview
	python3 topng.py

SRC := $(shell find $(LVGL)/src -name '*.c')
OBJ := $(patsubst $(LVGL)/src/%.c,obj/%.o,$(SRC))
F := -O2 -DLV_CONF_INCLUDE_SIMPLE -I. -I$(FW) -I$(LVGL)
obj/preview: preview.c $(FW)/charm_ui.c $(FW)/charm_face.c $(FW)/charm_ui.h $(wildcard $(FW)/charm_font_*.c) obj/lvgl.a
	cc $(F) -Wall preview.c $(FW)/charm_ui.c $(FW)/charm_face.c $(FW)/charm_font_*.c obj/lvgl.a -lm -o $@
obj/lvgl.a: $(OBJ)
	@find obj -name '*.o' | xargs ar rcs $@
obj/%.o: $(LVGL)/src/%.c lv_conf.h
	@mkdir -p $(dir $@); cc $(F) -w -c $< -o $@
