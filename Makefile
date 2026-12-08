CXX      = q++ -Vgcc_ntox86_64
CXXFLAGS = -std=gnu++17 -Wall -Wextra -O2 -g -Icommon
BIN      = build

EDGE_SRC = sensor/ring_buffer.cpp sensor/sensor_node.cpp \
           actuator/actuator_ctrl.cpp actuator/watchdog.cpp \
           actuator/edge_main.cpp \
           telemetry/snapshot.cpp telemetry/stress_injector.cpp
HDRS     = common/edge.h common/protocol.h common/rt_util.h

all: $(BIN)/edge_controller $(BIN)/ipc_security_broker $(BIN)/telemetry_client

$(BIN)/edge_controller: $(EDGE_SRC) $(HDRS) | $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $(EDGE_SRC)

$(BIN)/ipc_security_broker: broker/ipc_security_broker.cpp $(HDRS) | $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(BIN)/telemetry_client: telemetry/telemetry_client.cpp $(HDRS) | $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $< -lsocket

$(BIN):
	mkdir $(BIN)

clean:
	rm -rf $(BIN)
