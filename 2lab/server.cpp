#include <iostream>
#include <string>
#include <cstring>
#include <cctype>
#include <cstdlib>
#include <vector>
#include <ifaddrs.h>
#include <net/if.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>

// Функция для получения и вывода всех IP-адресов компьютера
void print_local_ips() {
    struct ifaddrs *ifaddr, *ifa;
    int family, n;
    char host[NI_MAXHOST];

    if (getifaddrs(&ifaddr) == -1) {
        perror("getifaddrs");
        return;
    }

    std::cout << "\n=== IP-адреса этого компьютера ===" << std::endl;
    
    // Проход по всем сетевым интерфейсам
    for (ifa = ifaddr, n = 0; ifa != NULL; ifa = ifa->ifa_next, n++) {
        if (ifa->ifa_addr == NULL)
            continue;

        family = ifa->ifa_addr->sa_family;

        // Отображаем только IPv4 адреса (можно добавить и IPv6)
        if (family == AF_INET) {
            int s = getnameinfo(ifa->ifa_addr,
                               sizeof(struct sockaddr_in),
                               host, NI_MAXHOST,
                               NULL, 0, NI_NUMERICHOST);
            if (s != 0) {
                std::cout << "getnameinfo() failed: " << gai_strerror(s) << std::endl;
                continue;
            }

            // Пропускаем локальную петлю (127.0.0.1) если нужно
            // if (strcmp(host, "127.0.0.1") != 0) {
                std::cout << "Интерфейс: " << ifa->ifa_name 
                          << " -> IP: " << host << std::endl;
            // }
        }
    }

    std::cout << "==================================" << std::endl << std::endl;
    freeifaddrs(ifaddr);
}

int main() {
    unsigned short port;
    
    // 1. Ввод порта с клавиатуры
    std::cout << "=== Настройка сервера шифрования ===" << std::endl;
    std::cout << "Введите порт для прослушивания (например, 2003): ";
    std::cin >> port;
    std::cin.ignore(); // Очистка буфера после ввода числа
    
    // 2. Вывод IP-адресов компьютера
    print_local_ips();
    
    std::cout << "Сервер будет принимать подключения со всех сетевых интерфейсов:" << std::endl;
    std::cout << "- Локальная петля (localhost/127.0.0.1)" << std::endl;
    std::cout << "- Локальная сеть (например, 192.168.x.x)" << std::endl;
    std::cout << "- Глобальная сеть (публичный IP)" << std::endl;
    std::cout << "=====================================" << std::endl;

    // Создание сокета
    int serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket < 0) {
        std::cerr << "Ошибка создания сокета: " << strerror(errno) << std::endl;
        return 1;
    }

    // Опция для переиспользования порта
    int opt = 1;
    if (setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        std::cerr << "Ошибка setsockopt: " << strerror(errno) << std::endl;
        close(serverSocket);
        return 1;
    }

    // Настройка адреса сервера
    sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    
    // INADDR_ANY позволяет принимать подключения со всех сетевых интерфейсов
    serverAddr.sin_addr.s_addr = INADDR_ANY;  // Ключевое изменение!
    serverAddr.sin_port = htons(port);

    // Привязка сокета
    if (bind(serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
        std::cerr << "Ошибка привязки сокета: " << strerror(errno) << std::endl;
        close(serverSocket);
        return 1;
    }

    // Начало прослушивания
    if (listen(serverSocket, 5) < 0) {  // Увеличиваем очередь подключений
        std::cerr << "Ошибка listen: " << strerror(errno) << std::endl;
        close(serverSocket);
        return 1;
    }

    std::cout << "\n[✓] Сервер запущен на порту " << port << std::endl;
    std::cout << "[*] Ожидание подключений..." << std::endl;
    std::cout << "[*] Для выхода нажмите Ctrl+C" << std::endl;

    // Основной цикл сервера (может обрабатывать несколько подключений)
    while (true) {
        // Принятие подключения
        sockaddr_in clientAddr;
        socklen_t clientSize = sizeof(clientAddr);
        int clientSocket = accept(serverSocket, (sockaddr*)&clientAddr, &clientSize);

        if (clientSocket < 0) {
            std::cerr << "Ошибка accept: " << strerror(errno) << std::endl;
            continue;  // Продолжаем ждать другие подключения
        }

        // 3. Вывод IP-адреса и порта подключившегося клиента
        char clientIP[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &(clientAddr.sin_addr), clientIP, sizeof(clientIP));
        unsigned short clientPort = ntohs(clientAddr.sin_port);
        
        std::cout << "\n[+] Новое подключение: " << clientIP << ":" << clientPort << std::endl;
        
        // Определение типа сети клиента
        std::string networkType = "Неизвестная сеть";
        if (strcmp(clientIP, "127.0.0.1") == 0 || strcmp(clientIP, "::1") == 0) {
            networkType = "Локальная петля (localhost)";
        } else if (strncmp(clientIP, "192.168.", 8) == 0 ||
                   strncmp(clientIP, "10.", 3) == 0 ||
                   strncmp(clientIP, "172.", 4) == 0) {
            networkType = "Локальная сеть (LAN)";
        } else {
            networkType = "Глобальная сеть (WAN/Internet)";
        }
        
        std::cout << "[*] Тип сети клиента: " << networkType << std::endl;

        char buffer[1024];
        ssize_t bytesReceived;

        // Получение данных от клиента
        bytesReceived = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
        if (bytesReceived > 0) {
            buffer[bytesReceived] = '\0'; // Добавляем нуль-терминатор
            std::string data(buffer);
            std::cout << "[←] Получено от клиента " << clientIP << ": " << data << std::endl;

            // ВАРИАНТ 3: Шифрование - увеличение кода каждого символа в 2 раза
            std::string result;
            for (char c : data) {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                    result += static_cast<char>(c * 2);
                }
                else {
                    result += c;
                }
            }

            std::cout << "[*] Зашифрованный результат: " << result << std::endl;

            // Отправка результата клиенту
            ssize_t sendResult = send(clientSocket, result.c_str(), result.size(), 0);
            if (sendResult < 0) {
                std::cerr << "[!] Ошибка отправки: " << strerror(errno) << std::endl;
            }
            else {
                std::cout << "[→] Результат отправлен клиенту " << clientIP << std::endl;
            }
        } else if (bytesReceived == 0) {
            std::cout << "[-] Клиент " << clientIP << " отключился" << std::endl;
        } else {
            std::cerr << "[!] Ошибка приема: " << strerror(errno) << std::endl;
        }

        // Закрытие соединения с клиентом
        close(clientSocket);
        std::cout << "[*] Соединение с " << clientIP << " закрыто" << std::endl;
        std::cout << "[*] Ожидание новых подключений..." << std::endl;
    }

    // Закрытие серверного сокета (эта строка обычно не достигается)
    close(serverSocket);

    std::cout << "\n[!] Сервер завершает работу" << std::endl;
    return 0;
}