#---------------------------------------------------------------------------------
# PS3NITE - Makefile para PSL1GHT (basado en la plantilla samples/template)
#   make assets   -> convierte PS3NITE_frenni.html a pkg/USRDIR (necesita python3, Pillow, numpy, ffmpeg)
#   make pkg      -> genera PS3NITE.pkg
#---------------------------------------------------------------------------------
.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "Define PSL1GHT en el entorno (export PSL1GHT=/ruta/a/psl1ght o /usr/local/ps3dev)")
endif
include $(PSL1GHT)/ppu_rules

TARGET   := PS3NITE
BUILD    := build
SOURCES  := source
SHADERS  := shaders
INCLUDES := source

TITLE     := PS3NITE
APPID     := PS3NITE01
CONTENTID := UP0001-$(APPID)_00-0000000000000000
SFOXML    := $(CURDIR)/sfo.xml
ICON0     := $(CURDIR)/ICON0.PNG
PIC1      := $(CURDIR)/PIC1.PNG

CFLAGS   = -O2 -Wall --std=gnu99 -mcpu=cell $(MACHDEP) $(INCLUDE)
CXXFLAGS = $(CFLAGS)
LDFLAGS  = $(MACHDEP) -Wl,-Map,$(notdir $@).map
LIBS     := -laudio -lrsx -lgcm_sys -lio -lsysutil -lrt -llv2 -lm
LIBDIRS  := $(PORTLIBS)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) $(foreach dir,$(SHADERS),$(CURDIR)/$(dir))
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR  := $(BUILDDIR)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
VCGFILES := $(foreach dir,$(SHADERS),$(notdir $(wildcard $(dir)/*.vcg)))
FCGFILES := $(foreach dir,$(SHADERS),$(notdir $(wildcard $(dir)/*.fcg)))
VPOFILES := $(VCGFILES:.vcg=.vpo)
FPOFILES := $(FCGFILES:.fcg=.fpo)

export OFILES   := $(CFILES:.c=.o) $(VPOFILES:.vpo=.vpo.o) $(FPOFILES:.fpo=.fpo.o)
export BINFILES := $(VPOFILES) $(FPOFILES)
export HFILES   := $(addsuffix .h,$(subst .,_,$(BINFILES)))
export INCLUDE  := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                   $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(PSL1GHT)/ppu/include -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib) -L$(PSL1GHT)/ppu/lib
export LD       := $(CC)

.PHONY: $(BUILD) clean pkg pkg-lite assets

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

assets:
	python3 tools/convert_assets.py game/PS3NITE_frenni.html pkg/USRDIR

clean:
	@echo clean ...
	@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).a $(OUTPUT)*.pkg

pkg: $(BUILD)
	@echo Creating PKG ...
	@mkdir -p $(BUILD)/pkg/USRDIR
	@cp $(ICON0) $(BUILD)/pkg/ICON0.PNG
	@[ -f $(PIC1) ] && cp $(PIC1) $(BUILD)/pkg/PIC1.PNG || true
	@cp -r pkg/USRDIR/. $(BUILD)/pkg/USRDIR/
	@$(SPRX) $(OUTPUT).elf
	@$(SELF_NPDRM) $(OUTPUT).elf $(BUILD)/pkg/USRDIR/EBOOT.BIN $(CONTENTID)
	@$(SFO) --title "$(TITLE)" --appid "$(APPID)" -f $(SFOXML) $(BUILD)/pkg/PARAM.SFO
	@$(PKG) --contentid $(CONTENTID) $(BUILD)/pkg/ $(OUTPUT).pkg

# paquete de prueba sin los datos del juego (para aislar problemas de instalacion)
pkg-lite: pkg
	@echo Creating LITE PKG ...
	@rm -rf $(BUILD)/lite && mkdir -p $(BUILD)/lite/USRDIR
	@cp $(BUILD)/pkg/ICON0.PNG $(BUILD)/pkg/PARAM.SFO $(BUILD)/lite/
	@cp $(BUILD)/pkg/USRDIR/EBOOT.BIN $(BUILD)/lite/USRDIR/
	@$(PKG) --contentid $(CONTENTID) $(BUILD)/lite/ $(OUTPUT)_lite.pkg

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).elf: $(OFILES)
# las cabeceras vertex_vpo.h / fragment_fpo.h las genera la regla de los .vpo.o/.fpo.o: compilar eso primero
$(filter-out %.vpo.o %.fpo.o,$(OFILES)): $(addsuffix .o,$(BINFILES))

-include $(DEPENDS)

endif
