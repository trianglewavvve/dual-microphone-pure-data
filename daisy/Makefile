TARGET = dual_mic

# Shared deps already cloned in pitch_ring_mod/
LIBDAISY_DIR = ../../pitch_ring_mod/libDaisy
DAISYSP_DIR  = ../../pitch_ring_mod/DaisySP
HOTHOUSE_DIR = ../../pitch_ring_mod/HothouseExamples

CPP_SOURCES = dual_mic.cpp $(HOTHOUSE_DIR)/src/hothouse.cpp

C_INCLUDES += -I$(HOTHOUSE_DIR)/src

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
