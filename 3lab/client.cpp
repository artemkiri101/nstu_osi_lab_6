#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <thread>
#include <atomic>
#include <mutex>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>

std::atomic<bool> running(true);
std::mutex io_mutex; // Мьютекс для синхронизации ввода/вывода

void clear_input_line() {
    // Очищаем текущую строку ввода
    std::cout << "\r" << std::string(50, ' ') << "\r";
    std::cout.flush();
}

void restore_prompt() {
    std::cout << "> ";
    std::cout.flush();
}

void client_thread(int ConnectSocket, char* rxbuf, int size) {
    while (running) {
        ssize_t result = recv(ConnectSocket, rxbuf, size - 1, 0);
        if (result > 0) {
            rxbuf[result] = 0;
            
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line(); // Очищаем строку с приглашением
                std::cout << rxbuf << std::endl; // Выводим сообщение
                restore_prompt(); // Восстанавливаем приглашение
            }
        }
        else if (result == 0) {
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line();
                std::cout << "\n[!] Сервер разорвал соединение" << std::endl;
            }
            running = false;
            break;
        }
        else {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line();
                std::cerr << "\n[!] Ошибка приема: " << strerror(errno) << std::endl;
                running = false;
            }
            break;
        }
    }
}

int client() {
    int ConnectSocket;
    const int size = 1024;
    char* rxbuf = new char[size];
    char* txbuf = new char[size];
    char ip[50];
    char username[33];
    std::string message;
    unsigned short port;

    std::cout << "=== Настройка клиента ===" << std::endl;
    
    // Ввод адреса сервера
    std::cout << "Адрес сервера (IP или домен, localhost для петли): ";
    std::cin.getline(ip, sizeof(ip));
    
    // Ввод порта
    std::cout << "Порт сервера: ";
    std::cin >> port;
    std::cin.ignore();
    
    // Ввод имени пользователя
    std::cout << "Ваше имя: ";
    std::cin.getline(username, sizeof(username));

    // Разрешение доменного имени
    struct hostent *server;
    struct in_addr **addr_list;
    char resolved_ip[INET_ADDRSTRLEN];
    
    struct sockaddr_in sa;
    if (inet_pton(AF_INET, ip, &(sa.sin_addr)) != 1) {
        if (strcmp(ip, "localhost") == 0) {
            strcpy(resolved_ip, "127.0.0.1");
            strcpy(ip, resolved_ip);
            std::cout << "[*] localhost преобразован в 127.0.0.1" << std::endl;
        } else {
            std::cout << "[*] Разрешение доменного имени: " << ip << "..." << std::endl;
            server = gethostbyname(ip);
            if (server == NULL) {
                std::cerr << "[!] Не удалось разрешить имя: " << hstrerror(h_errno) << std::endl;
                delete[] rxbuf;
                delete[] txbuf;
                return 1;
            }
            
            addr_list = (struct in_addr **)server->h_addr_list;
            inet_ntop(AF_INET, addr_list[0], resolved_ip, sizeof(resolved_ip));
            std::cout << "[*] Разрешено в IP: " << resolved_ip << std::endl;
            strncpy(ip, resolved_ip, sizeof(ip));
        }
    }

    // Создание сокета
    ConnectSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (ConnectSocket < 0) {
        std::cerr << "[!] Ошибка создания сокета: " << strerror(errno) << std::endl;
        delete[] rxbuf;
        delete[] txbuf;
        return 1;
    }

    // Настройка таймаутов
    struct timeval timeout;
    timeout.tv_sec = 5;
    timeout.tv_usec = 0;
    
    if (setsockopt(ConnectSocket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        std::cerr << "[!] Ошибка настройки таймаута: " << strerror(errno) << std::endl;
    }

    // Настройка адреса сервера
    sockaddr_in ServerAddr;
    memset(&ServerAddr, 0, sizeof(ServerAddr));
    ServerAddr.sin_family = AF_INET;
    ServerAddr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip, &ServerAddr.sin_addr) <= 0) {
        std::cerr << "[!] Неверный адрес: " << strerror(errno) << std::endl;
        close(ConnectSocket);
        delete[] rxbuf;
        delete[] txbuf;
        return 1;
    }

    // Подключение к серверу
    std::cout << "[*] Подключение к " << ip << ":" << port << "..." << std::endl;
    
    if (connect(ConnectSocket, (sockaddr*)&ServerAddr, sizeof(ServerAddr)) < 0) {
        std::cerr << "[!] Ошибка подключения: " << strerror(errno) << std::endl;
        
        if (errno == ECONNREFUSED) {
            std::cout << "  - Сервер не отвечает" << std::endl;
            std::cout << "  - Проверьте, запущен ли сервер" << std::endl;
            std::cout << "  - Проверьте правильность порта" << std::endl;
        } else if (errno == ETIMEDOUT) {
            std::cout << "  - Таймаут соединения" << std::endl;
            std::cout << "  - Проверьте доступность сети" << std::endl;
        } else if (errno == ENETUNREACH) {
            std::cout << "  - Сеть недоступна" << std::endl;
        }
        
        close(ConnectSocket);
        delete[] rxbuf;
        delete[] txbuf;
        return 1;
    }

    std::cout << "[✓] Успешно подключено к серверу!" << std::endl;
    std::cout << "\n=== Чат открыт ===" << std::endl;
    std::cout << "Команды:" << std::endl;
    std::cout << "  /info - информация о сервере" << std::endl;
    std::cout << "  /exit или Ctrl+C - выход" << std::endl;
    std::cout << "=============================" << std::endl;

    // Запуск потока для приема сообщений
    std::thread t(client_thread, ConnectSocket, rxbuf, size);
    t.detach();

    // Отправка имени пользователя
    int result = snprintf(txbuf, size, "username|%s", username);
    send(ConnectSocket, txbuf, result, 0);

    // Основной цикл ввода сообщений
    while (running) {
        {
            std::lock_guard<std::mutex> lock(io_mutex);
            std::cout << "> ";
        }
        
        if (!std::getline(std::cin, message)) {
            break;
        }

        // Проверка команд
        if (message == "/exit" || message == "/quit") {
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                std::cout << "[*] Выход из чата..." << std::endl;
            }
            running = false;
            break;
        }
        else if (message == "/info") {
            result = snprintf(txbuf, size, "info|");
            send(ConnectSocket, txbuf, result, 0);
            continue;
        }

        if (message.empty()) {
            continue;
        }

        result = snprintf(txbuf, size, "message|%s", message.c_str());
        ssize_t sent = send(ConnectSocket, txbuf, result, 0);
        
        if (sent < 0) {
            std::lock_guard<std::mutex> lock(io_mutex);
            std::cerr << "[!] Ошибка отправки: " << strerror(errno) << std::endl;
            running = false;
            break;
        }
    }

    running = false;
    close(ConnectSocket);
    
    delete[] rxbuf;
    delete[] txbuf;
    
    std::cout << "[*] Клиент завершает работу..." << std::endl;
    return 0;
}

int main(int argc, char* argv[]) {
    setlocale(LC_ALL, "ru_RU.UTF-8");
    
    std::cout << "=== Универсальный чат-клиент ===" << std::endl;
    std::cout << "Подключение к:" << std::endl;
    std::cout << "  - Локальному серверу: localhost или 127.0.0.1" << std::endl;
    std::cout << "  - Серверу в локальной сети: 192.168.x.x" << std::endl;
    std::cout << "  - Серверу в интернете: доменное имя или публичный IP" << std::endl;
    std::cout << "=================================" << std::endl;
    
    return client();
}