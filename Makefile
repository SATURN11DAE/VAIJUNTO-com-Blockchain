CXX      := g++
# O backlog padrao do httplib e 5: rajadas de conexoes simultaneas (teste em massa) tomam "connection reset".
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -pthread -Iheaders -Ibibliotecas -DCPPHTTPLIB_LISTEN_BACKLOG=512
LDFLAGS  := -pthread

TARGET     := vaijunto_no
CLI_TARGET := vaijunto_cli
BUILD      := build

SRCS := source/main.cpp \
	source/util.cpp \
	source/assinatura.cpp \
	source/io.cpp \
	source/protocoloConsorcio.cpp \
	source/protocoloCliente.cpp \
	source/terminalServidor.cpp

# O terminal do cliente so fala HTTP, mas util.cpp (regras do ledger) ainda depende de assinatura.cpp
CLI_SRCS := source/terminalCliente.cpp \
	source/util.cpp \
	source/assinatura.cpp

# Ed25519: TweetNaCl (dominio publico), escrita em C
CC       := gcc
CFLAGS   := -O2 -Wall -Ibibliotecas
CRYPTO_OBJ := $(BUILD)/tweetnacl.o

OBJS     := $(patsubst source/%.cpp,$(BUILD)/%.o,$(SRCS))
CLI_OBJS := $(patsubst source/%.cpp,$(BUILD)/%.o,$(CLI_SRCS))

all: $(TARGET) $(CLI_TARGET)

$(TARGET): $(OBJS) $(CRYPTO_OBJ)
	$(CXX) $(OBJS) $(CRYPTO_OBJ) -o $(TARGET) $(LDFLAGS)

$(CLI_TARGET): $(CLI_OBJS) $(CRYPTO_OBJ)
	$(CXX) $(CLI_OBJS) $(CRYPTO_OBJ) -o $(CLI_TARGET) $(LDFLAGS)

$(BUILD)/tweetnacl.o: bibliotecas/tweetnacl.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: source/%.cpp
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD) $(TARGET) $(CLI_TARGET)

clean-ledgers:
	rm -rf ledgers

.PHONY: all clean clean-ledgers
