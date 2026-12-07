#include <winsock2.h>
#include <cstdio>

int main() {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in me{};
    me.sin_family = AF_INET;
    me.sin_port = htons(5005);
    me.sin_addr.s_addr = INADDR_ANY;
    if (bind(s, (sockaddr *)&me, sizeof me) != 0) {
        printf("bind failed: %d\n", WSAGetLastError());
        return 1;
    }
    printf("Irrigation dashboard listening on UDP 5005 (Ctrl+C to stop)\n");
    char buf[512];
    for (;;) {
        int n = recv(s, buf, sizeof buf - 1, 0);
        if (n <= 0) continue;
        buf[n] = '\0';
        printf("%s\n", buf);
        fflush(stdout);
    }
}
