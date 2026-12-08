SHELL    := /bin/bash

CXX      := g++
# O backlog padrao do httplib e 5: rajadas de conexoes simultaneas (teste em massa) tomam "connection reset".
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -pthread -Iheaders -Ibibliotecas -DCPPHTTPLIB_LISTEN_BACKLOG=512
LDFLAGS  := -pthread

TARGET     := vaijunto_no
CLI_TARGET := vaijunto_cli
BUILD      := build

END0 ?= 127.0.0.1:8081
END1 ?= 127.0.0.1:8082
END2 ?= 127.0.0.1:8083
END3 ?= 127.0.0.1:8084
END4 ?= 127.0.0.1:8085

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


# Chaves privadas de demonstração
CHAVE_0 := 30e96f132c5f88e6b61541c9c09fea39fc2de586a36ec774f8d5a3cbc48a216d7318ca018e3fa6ac00590c15fb7a160a37d2526a5cf248a16fb1cb73179caaf2
CHAVE_1 := 166b0821ae879ae93c4b21e820f0ce3aca233290c0c6f72ad2edd659709f6a9d3c547e0231afadb238a9ff88cb49a66861dcd4e94344606f9037bebdd84db2b0
CHAVE_2 := 9817854262e23c0be96c3d60b0c71dfa0076a9a7d51a2266ce27f3bc272cb23577854edf54102e2d6eb69257b04006237ac0574aac7d9021ace1901884e3fc89
CHAVE_3 := 81afe14d7b4e963385de2949f35c95ac0535bd97f796b00e8c8872466ed0750397df94224864af507907a7f51a31785d44c973d12e73d822ee3cff16173bcd01
CHAVE_4 := d1130afaf3e71da7e22094c10aeaeca6d8e9f62dd95b7af84e187a2c239aaa8b912d75e249558366b4239df33c3b53af0cfaf80399988a7a3d6397a54473f2ad

executar: $(TARGET)
	@case "$(ID)" in \
		0) chave="$(CHAVE_0)" ;; \
		1) chave="$(CHAVE_1)" ;; \
		2) chave="$(CHAVE_2)" ;; \
		3) chave="$(CHAVE_3)" ;; \
		4) chave="$(CHAVE_4)" ;; \
		*) echo "Uso: make executar ID=0 (IDs: 0 a 4)"; exit 1 ;; \
	esac; \
	if ! [[ "$$chave" =~ ^[0-9a-fA-F]{128}$$ ]]; then \
		echo "Erro: chave privada invalida."; exit 1; \
	fi; \
	VAIJUNTO_NO_PRIVADA="$$chave" ./$(TARGET) "$(ID)" "$(END0)" "$(END1)" "$(END2)" "$(END3)" "$(END4)"

.PHONY: all clean clean-ledgers executar