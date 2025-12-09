#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <thread>
#include <algorithm>
#include <mutex>
#include <ifaddrs.h>
#include <net/if.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>

std::mutex clients_mutex;
std::mutex cout_mutex; // Мьютекс для синхронизации вывода

// Функция для получения всех IP-адресов интерфейсов
void print_local_ips() {
    struct ifaddrs *ifaddr, *ifa;
    int family, n;
    char host[NI_MAXHOST];

    if (getifaddrs(&ifaddr) == -1) {
        perror("getifaddrs");
        return;
    }

    std::cout << "\n=== Сетевые интерфейсы сервера ===" << std::endl;
    
    for (ifa = ifaddr, n = 0; ifa != NULL; ifa = ifa->ifa_next, n++) {
        if (ifa->ifa_addr == NULL)
            continue;

        family = ifa->ifa_addr->sa_family;

        if (family == AF_INET || family == AF_INET6) {
            int s = getnameinfo(ifa->ifa_addr,
                               (family == AF_INET) ? sizeof(struct sockaddr_in) :
                                                     sizeof(struct sockaddr_in6),
                               host, NI_MAXHOST,
                               NULL, 0, NI_NUMERICHOST);
            if (s != 0) {
                std::cout << "getnameinfo() failed: " << gai_strerror(s) << std::endl;
                continue;
            }

            std::cout << "Интерфейс: " << ifa->ifa_name 
                      << " (" << ((family == AF_INET) ? "IPv4" : "IPv6") << ")"
                      << " Адрес: " << host << std::endl;
        }
    }

    std::cout << "==================================" << std::endl << std::endl;
    freeifaddrs(ifaddr);
}

// Функция для отправки сообщения всем клиентам
void broadcast_message(const char* message, int sender_socket, std::vector<int>& clients) {
    std::lock_guard<std::mutex> lock(clients_mutex);
    
    for (int sock : clients) {
        if (sock != sender_socket) {
            send(sock, message, strlen(message), 0);
        }
    }
}

void server_thread(int ClientSocket, sockaddr_in ClientAddr, std::vector<int>& clients) {
    const int size = 1024;
    char* rxbuf = new char[size];
    char* txbuf = new char[size];
    std::string username = "anonymous";
    
    {
        std::lock_guard<std::mutex> lock(clients_mutex);
        clients.push_back(ClientSocket);
    }

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &(ClientAddr.sin_addr), ip, sizeof(ip));
    
    {
        std::lock_guard<std::mutex> lock(cout_mutex);
        printf("\n[+] Новое подключение: %s:%hu\n", ip, ntohs(ClientAddr.sin_port));
        printf("[ %s@%s:%hu присоединился к чату ]\n", username.c_str(), ip, ntohs(ClientAddr.sin_port));
    }

    // Уведомление о присоединении
    int result = snprintf(txbuf, size, "\n[ %s@%s:%hu присоединился к чату ]", 
                         username.c_str(), ip, ntohs(ClientAddr.sin_port));
    if (result > size) result = size;
    
    broadcast_message(txbuf, ClientSocket, clients);
    
    // Отправляем приветственное сообщение самому клиенту
    const char* welcome_msg = "\n[✓] Вы подключились к чату. Активных участников: ";
    send(ClientSocket, welcome_msg, strlen(welcome_msg), 0);
    
    {
        std::lock_guard<std::mutex> lock(clients_mutex);
        char count_msg[100];
        snprintf(count_msg, sizeof(count_msg), "%zu\n", clients.size());
        send(ClientSocket, count_msg, strlen(count_msg), 0);
    }

    while (true) {
        ssize_t bytes_received = recv(ClientSocket, rxbuf, size - 1, 0);
        if (bytes_received > 0) {
            rxbuf[bytes_received] = 0;
            std::string body = rxbuf;
            size_t sep = body.find('|');

            if (sep != std::string::npos) {
                std::string cmd = body.substr(0, sep);
                std::string text = body.substr(sep + 1);

                if (cmd == "username") {
                    {
                        std::lock_guard<std::mutex> lock(cout_mutex);
                        printf("[ %s@%s:%hu сменил имя на %s ]\n", 
                               username.c_str(), ip, ntohs(ClientAddr.sin_port), text.c_str());
                    }

                    result = snprintf(txbuf, size, "\n[ %s@%s:%hu сменил имя на %s ]", 
                                     username.c_str(), ip, ntohs(ClientAddr.sin_port), text.c_str());
                    if (result > size) result = size;

                    username = text;
                    broadcast_message(txbuf, ClientSocket, clients);
                }
                else if (cmd == "message") {
                    {
                        std::lock_guard<std::mutex> lock(cout_mutex);
                        printf("<%s@%s:%hu> %s\n", username.c_str(), ip, ntohs(ClientAddr.sin_port), text.c_str());
                    }

                    result = snprintf(txbuf, size, "\n<%s@%s:%hu> %s", 
                                     username.c_str(), ip, ntohs(ClientAddr.sin_port), text.c_str());
                    if (result > size) result = size;

                    broadcast_message(txbuf, ClientSocket, clients);
                }
                else if (cmd == "info") {
                    char server_info[512];
                    snprintf(server_info, sizeof(server_info),
                            "\n[INFO] Вы подключены к серверу. Активных клиентов: %zu\n",
                            clients.size());
                    send(ClientSocket, server_info, strlen(server_info), 0);
                }
                else {
                    {
                        std::lock_guard<std::mutex> lock(cout_mutex);
                        printf("[ %s@%s:%hu отправил неизвестную команду: %s ]\n", 
                               username.c_str(), ip, ntohs(ClientAddr.sin_port), cmd.c_str());
                    }
                }
            }
            else {
                {
                    std::lock_guard<std::mutex> lock(cout_mutex);
                    printf("[ %s@%s:%hu отправил некорректное сообщение: %s ]\n", 
                           username.c_str(), ip, ntohs(ClientAddr.sin_port), body.c_str());
                }
            }
        }
        else if (bytes_received == 0) {
            {
                std::lock_guard<std::mutex> lock(cout_mutex);
                printf("[-] Клиент %s:%hu отключился\n", ip, ntohs(ClientAddr.sin_port));
            }
            break;
        }
        else {
            perror("recv");
            break;
        }
    }

    {
        std::lock_guard<std::mutex> lock(cout_mutex);
        printf("[ %s@%s:%hu покинул чат ]\n", username.c_str(), ip, ntohs(ClientAddr.sin_port));
    }
    
    {
        std::lock_guard<std::mutex> lock(clients_mutex);
        clients.erase(std::remove(clients.begin(), clients.end(), ClientSocket), clients.end());
    }
    
    close(ClientSocket);

    result = snprintf(txbuf, size, "\n[ %s@%s:%hu покинул чат ]", 
                     username.c_str(), ip, ntohs(ClientAddr.sin_port));
    if (result > size) result = size;

    broadcast_message(txbuf, -1, clients); // -1 означает, что отправитель уже отключился

    delete[] rxbuf;
    delete[] txbuf;
}

int server() {
    int ListenSocket, ClientSocket;
    unsigned short port;

    // Ввод порта с клавиатуры
    std::cout << "=== Настройка сервера ===" << std::endl;
    std::cout << "Введите номер порта для прослушивания: ";
    std::cin >> port;
    std::cin.ignore();

    // Вывод IP-адресов сервера
    print_local_ips();

    // Создание сокета
    ListenSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (ListenSocket < 0) {
        std::cerr << "Ошибка создания сокета: " << strerror(errno) << std::endl;
        return 1;
    }

    // Опция для переиспользования порта
    int opt = 1;
    if (setsockopt(ListenSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        std::cerr << "Ошибка setsockopt: " << strerror(errno) << std::endl;
        close(ListenSocket);
        return 1;
    }

    // Настройка адреса сервера
    sockaddr_in ServerAddr;
    memset(&ServerAddr, 0, sizeof(ServerAddr));
    ServerAddr.sin_family = AF_INET;
    ServerAddr.sin_port = htons(port);
    ServerAddr.sin_addr.s_addr = INADDR_ANY;

    // Привязка сокета
    if (bind(ListenSocket, (sockaddr*)&ServerAddr, sizeof(ServerAddr)) < 0) {
        std::cerr << "Ошибка привязки сокета: " << strerror(errno) << std::endl;
        close(ListenSocket);
        return 1;
    }

    // Начало прослушивания
    if (listen(ListenSocket, 50) < 0) {
        std::cerr << "Ошибка listen: " << strerror(errno) << std::endl;
        close(ListenSocket);
        return 1;
    }

    std::cout << "\n=== Сервер запущен ===" << std::endl;
    std::cout << "Порт: " << port << std::endl;
    std::cout << "Режим: принимаем подключения со всех сетевых интерфейсов" << std::endl;
    std::cout << "Ожидание подключений..." << std::endl;
    std::cout << "==================================" << std::endl;

    std::vector<int> clients;

    while (true) {
        sockaddr_in ClientAddr;
        socklen_t ClientAddrSize = sizeof(ClientAddr);
        ClientSocket = accept(ListenSocket, (struct sockaddr*)&ClientAddr, &ClientAddrSize);
        
        if (ClientSocket < 0) {
            std::cerr << "Ошибка accept: " << strerror(errno) << std::endl;
            continue;
        }

        std::thread t(server_thread, ClientSocket, ClientAddr, std::ref(clients));
        t.detach();
    }

    close(ListenSocket);
    return 0;
}

int main(int argc, char* argv[]) {
    setlocale(LC_ALL, "ru_RU.UTF-8");
    
    std::cout << "=== Чат-сервер с поддержкой всех типов сетей ===" << std::endl;
    std::cout << "Поддерживаемые подключения:" << std::endl;
    std::cout << "  - Локальная сеть (LAN)" << std::endl;
    std::cout << "  - Глобальная сеть (WAN/Internet)" << std::endl;
    std::cout << "  - Внутренняя петля (localhost)" << std::endl;
    std::cout << "================================================" << std::endl;
    
    return server();
}