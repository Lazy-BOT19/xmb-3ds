#---------------------------------------------------------------------------------
# XMB3DS Makefile — Nintendo 3DS Homebrew
# Supports paths with spaces and builds both .3dsx and .cia with RomFS
#---------------------------------------------------------------------------------

DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
CTRULIB   ?= $(DEVKITPRO)/libctru

export PATH := $(DEVKITARM)/bin:$(DEVKITPRO)/tools/bin:$(PATH)

CC        := $(DEVKITARM)/bin/arm-none-eabi-gcc
CXX       := $(DEVKITARM)/bin/arm-none-eabi-g++
NM        := $(DEVKITARM)/bin/arm-none-eabi-nm
3DSXTOOL  := $(DEVKITPRO)/tools/bin/3dsxtool
SMDHTOOL  := $(DEVKITPRO)/tools/bin/smdhtool
BANNERTOOL:= $(DEVKITPRO)/tools/bin/bannertool
MAKEROM   := $(DEVKITPRO)/tools/bin/makerom
MKROMFS   := $(DEVKITPRO)/tools/bin/mkromfs3ds

#---------------------------------------------------------------------------------
# Project configuration
#---------------------------------------------------------------------------------
TARGET           := XMB3DS
BUILD            := build
SOURCES          := source
INCLUDES         := source

APP_TITLE        := XMB3DS
APP_DESCRIPTION  := XMB CrossMediaBar for Nintendo 3DS
APP_AUTHOR       := Lazy-BOT19
APP_ICON         := $(CTRULIB)/default_icon.png

APP_TITLE_ID     := 0x000400000F800100
APP_PRODUCT_CODE := CTR-P-XMB3
APP_UNIQUE_ID    := 0xF8001

#---------------------------------------------------------------------------------
# Compiler / linker flags
#---------------------------------------------------------------------------------
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS   := -g -Wall -O2 -mword-relocations \
            -ffunction-sections -fdata-sections \
            $(ARCH) -DARM11 -D__3DS__ \
            -I$(INCLUDES) \
            -I$(CTRULIB)/include \
            -I$(DEVKITPRO)/portlibs/3ds/include

CXXFLAGS := $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

ASFLAGS  := -g $(ARCH)

LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(TARGET).map

LIBDIRS  := -L$(CTRULIB)/lib -L$(DEVKITPRO)/portlibs/3ds/lib
LIBS     := -lcitro2d -lcitro3d -lctru -lm

# Source and Object files
CFILES   := $(wildcard $(SOURCES)/*.c)
CPPFILES := $(wildcard $(SOURCES)/*.cpp)
SFILES   := $(wildcard $(SOURCES)/*.s)

OBJS     := $(patsubst $(SOURCES)/%.c,$(BUILD)/%.o,$(CFILES)) \
            $(patsubst $(SOURCES)/%.cpp,$(BUILD)/%.o,$(CPPFILES)) \
            $(patsubst $(SOURCES)/%.s,$(BUILD)/%.o,$(SFILES))

DEPS     := $(OBJS:.o=.d)

#---------------------------------------------------------------------------------
# Targets
#---------------------------------------------------------------------------------
.PHONY: all clean cia banner_assets romfs_assets

all: $(TARGET).3dsx

$(BUILD):
	@mkdir -p $(BUILD)

-include $(DEPS)

$(BUILD)/%.o: $(SOURCES)/%.c | $(BUILD)
	@echo "CC  $<"
	@$(CC) -MMD -MP -MF $(@:.o=.d) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: $(SOURCES)/%.cpp | $(BUILD)
	@echo "CXX $<"
	@$(CXX) -MMD -MP -MF $(@:.o=.d) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: $(SOURCES)/%.s | $(BUILD)
	@echo "AS  $<"
	@$(CC) -MMD -MP -MF $(@:.o=.d) -x assembler-with-cpp $(ASFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS)
	@echo "LD  $@"
	@$(CC) $(LDFLAGS) $(OBJS) $(LIBDIRS) $(LIBS) -o $@
	@$(NM) -CSn $@ > $(TARGET).lst

$(TARGET).smdh: Makefile
	@echo "SMDH $@"
	@$(SMDHTOOL) --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" "$(APP_ICON)" $@

#---------------------------------------------------------------------------------
# RomFS Generation (Icons spritesheet & Sound effects)
#---------------------------------------------------------------------------------
romfs_assets: | $(BUILD)
	@python3 scripts/generate_xmb_assets.py
	@$(MKROMFS) romfs $(BUILD)/romfs.bin
	@echo "=> Built RomFS archive $(BUILD)/romfs.bin"

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh romfs_assets
	@echo "3DSX $@"
	@$(3DSXTOOL) $(TARGET).elf $@ --smdh=$(TARGET).smdh --romfs=$(BUILD)/romfs.bin
	@echo "=> Successfully built $(TARGET).3dsx"

#---------------------------------------------------------------------------------
# CIA generation
#---------------------------------------------------------------------------------
banner_assets: | $(BUILD)
	@python3 scripts/make_assets.py $(BUILD)/banner.png $(BUILD)/silent.wav
	@$(BANNERTOOL) makebanner -i $(BUILD)/banner.png -a $(BUILD)/silent.wav -o $(BUILD)/banner.bnr
	@$(BANNERTOOL) makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i "$(APP_ICON)" -o $(BUILD)/icon.icn

cia: $(TARGET).elf banner_assets romfs_assets
	@echo "MAKEROM $(TARGET).cia"
	@$(MAKEROM) -f cia -o $(TARGET).cia -elf $(TARGET).elf -rsf app.rsf \
		-icon $(BUILD)/icon.icn -banner $(BUILD)/banner.bnr \
		-DAPP_TITLE="$(APP_TITLE)" \
		-DAPP_PRODUCT_CODE="$(APP_PRODUCT_CODE)" \
		-DAPP_UNIQUE_ID="$(APP_UNIQUE_ID)" \
		-major 1 -minor 0 -micro 0
	@echo "=> Successfully built $(TARGET).cia"

clean:
	@echo "Cleaning..."
	@rm -rf $(BUILD) $(TARGET).3dsx $(TARGET).smdh $(TARGET).elf $(TARGET).cia $(TARGET).map $(TARGET).lst
	@echo "Clean complete."
