#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <thread>
#include <atomic>
#include <mutex>

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Iphlpapi.lib")

std::atomic<bool> running(true);
std::mutex io_mutex;

void clear_input_line() {
    std::cout << "\r" << std::string(50, ' ') << "\r";
    std::cout.flush();
}

void restore_prompt() {
    std::cout << "> ";
    std::cout.flush();
}

void client_thread(SOCKET ConnectSocket, char* rxbuf, int size) {
    while (running) {
        int result = recv(ConnectSocket, rxbuf, size - 1, 0);
        if (result > 0) {
            rxbuf[result] = 0;
            
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line();
                std::cout << rxbuf << std::endl;
                restore_prompt();
            }
        }
        else if (result == 0) {
            // Сервер закрыл соединение
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line();
                std::cout << "\n[!] Сервер разорвал соединение" << std::endl;
                std::cout << "[*] Нажмите Enter для выхода..." << std::endl;
            }
            running = false;
            break;
        }
        else {
            int error = WSAGetLastError();
            
            // Если это просто таймаут, продолжаем ждать
            if (error == WSAETIMEDOUT || error == WSAEWOULDBLOCK) {
                // Просто продолжаем цикл - это нормально для неблокирующих операций
                Sleep(100); // Небольшая пауза, чтобы не грузить процессор
                continue;
            }
            
            // Другие ошибки - выводим сообщение, но НЕ завершаем работу
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                clear_input_line();
                
                // Определяем тип ошибки
                switch (error) {
                    case WSAECONNRESET:
                        std::cout << "\n[!] Соединение сброшено сервером. Ожидание восстановления..." << std::endl;
                        break;
                    case WSAECONNABORTED:
                        std::cout << "\n[!] Соединение прервано. Ожидание восстановления..." << std::endl;
                        break;
                    case WSAENETDOWN:
                        std::cout << "\n[!] Сеть недоступна. Ожидание восстановления..." << std::endl;
                        break;
                    case WSAENETRESET:
                        std::cout << "\n[!] Сеть разорвана. Ожидание восстановления..." << std::endl;
                        break;
                    case WSAENOTCONN:
                        std::cout << "\n[!] Соединение не установлено. Ожидание восстановления..." << std::endl;
                        break;
                    default:
                        std::cout << "\n[!] Ошибка сети: " << error << ". Ожидание восстановления..." << std::endl;
                        break;
                }
                
                restore_prompt();
                
                // Ждем 5 секунд перед повторной попыткой
                for (int i = 5; i > 0 && running; i--) {
                    std::cout << "\rОжидание " << i << " сек...   ";
                    std::cout.flush();
                    Sleep(1000);
                }
                std::cout << "\r" << std::string(30, ' ') << "\r";
                restore_prompt();
            }
            
            // НЕ выходим из цикла, продолжаем попытки
            continue;
        }
    }
    
    // Очищаем буфер при выходе
    {
        std::lock_guard<std::mutex> lock(io_mutex);
        std::cout << "\n[*] Поток приема сообщений завершен" << std::endl;
    }
}

int client() {
    WSADATA wsaData;
    SOCKET ConnectSocket = INVALID_SOCKET;
    const int size = 1024;
    char* rxbuf = new char[size];
    char* txbuf = new char[size];
    char ip[50];
    char username[33];
    std::string message;
    unsigned short port;

    // Инициализация Winsock
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (result != 0) {
        std::cerr << "[!] Ошибка инициализации Winsock: " << result << std::endl;
        delete[] rxbuf;
        delete[] txbuf;
        return 1;
    }

    // Настройка консоли для русского языка
    SetConsoleOutputCP(1251);
    SetConsoleCP(1251);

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
    hostent* server = NULL;
    in_addr** addr_list = NULL;
    char resolved_ip[INET_ADDRSTRLEN];

    // Проверяем, является ли ввод IP-адресом
    unsigned long addr = inet_addr(ip);
    if (addr == INADDR_NONE) {
        // Не IP, пытаемся разрешить доменное имя
        if (_stricmp(ip, "localhost") == 0) {
            strcpy_s(resolved_ip, "127.0.0.1");
            strcpy_s(ip, resolved_ip);
            std::cout << "[*] localhost преобразован в 127.0.0.1" << std::endl;
        }
        else {
            std::cout << "[*] Разрешение доменного имени: " << ip << "..." << std::endl;
            server = gethostbyname(ip);
            if (server == NULL) {
                std::cerr << "[!] Не удалось разрешить имя: " << WSAGetLastError() << std::endl;
                WSACleanup();
                delete[] rxbuf;
                delete[] txbuf;
                return 1;
            }
            
            addr_list = (in_addr**)server->h_addr_list;
            strcpy_s(resolved_ip, inet_ntoa(*addr_list[0]));
            std::cout << "[*] Разрешено в IP: " << resolved_ip << std::endl;
            strcpy_s(ip, resolved_ip);
        }
    }

    // Создание сокета
    ConnectSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ConnectSocket == INVALID_SOCKET) {
        std::cerr << "[!] Ошибка создания сокета: " << WSAGetLastError() << std::endl;
        WSACleanup();
        delete[] rxbuf;
        delete[] txbuf;
        return 1;
    }

    // Настройка неблокирующего режима для устойчивости
    u_long mode = 1; // 1 = неблокирующий, 0 = блокирующий
    if (ioctlsocket(ConnectSocket, FIONBIO, &mode) != 0) {
        std::cout << "[*] Не удалось установить неблокирующий режим, продолжаем в блокирующем..." << std::endl;
    }

    // Настройка адреса сервера
    sockaddr_in ServerAddr;
    memset(&ServerAddr, 0, sizeof(ServerAddr));
    ServerAddr.sin_family = AF_INET;
    ServerAddr.sin_port = htons(port);
    ServerAddr.sin_addr.s_addr = inet_addr(ip);

    // Подключение к серверу
    std::cout << "[*] Подключение к " << ip << ":" << port << "..." << std::endl;
    
    result = connect(ConnectSocket, (sockaddr*)&ServerAddr, sizeof(ServerAddr));
    if (result == SOCKET_ERROR) {
        int error = WSAGetLastError();
        
        // Для неблокирующего сокета WSAEWOULDBLOCK - это нормально
        if (error != WSAEWOULDBLOCK) {
            std::cerr << "[!] Ошибка подключения: " << error << std::endl;
            
            if (error == WSAECONNREFUSED) {
                std::cout << "  - Сервер не отвечает" << std::endl;
                std::cout << "  - Проверьте, запущен ли сервер" << std::endl;
                std::cout << "  - Проверьте правильность порта" << std::endl;
            }
            else if (error == WSAETIMEDOUT) {
                std::cout << "  - Таймаут соединения" << std::endl;
                std::cout << "  - Проверьте доступность сети" << std::endl;
            }
            else if (error == WSAENETUNREACH) {
                std::cout << "  - Сеть недоступна" << std::endl;
            }
            
            closesocket(ConnectSocket);
            WSACleanup();
            delete[] rxbuf;
            delete[] txbuf;
            return 1;
        }
        else {
            std::cout << "[*] Ожидание установки соединения..." << std::endl;
            
            // Ждем установки соединения
            fd_set writefds;
            FD_ZERO(&writefds);
            FD_SET(ConnectSocket, &writefds);
            
            timeval timeout;
            timeout.tv_sec = 10;
            timeout.tv_usec = 0;
            
            result = select(0, NULL, &writefds, NULL, &timeout);
            if (result <= 0) {
                std::cerr << "[!] Таймаут при установке соединения" << std::endl;
                closesocket(ConnectSocket);
                WSACleanup();
                delete[] rxbuf;
                delete[] txbuf;
                return 1;
            }
        }
    }

    std::cout << "[✓] Успешно подключено к серверу!" << std::endl;
    std::cout << "\n=== Чат открыт ===" << std::endl;
    std::cout << "Команды:" << std::endl;
    std::cout << "  /info - информация о сервере" << std::endl;
    std::cout << "  /exit или Ctrl+C - выход" << std::endl;
    std::cout << "  /reconnect - переподключиться к серверу" << std::endl;
    std::cout << "=============================" << std::endl;

    // Запуск потока для приема сообщений
    std::thread t(client_thread, ConnectSocket, rxbuf, size);
    t.detach();

    // Отправка имени пользователя
    result = _snprintf(txbuf, size, "username|%s", username);
    int send_result = send(ConnectSocket, txbuf, result, 0);
    if (send_result == SOCKET_ERROR) {
        std::cout << "[!] Не удалось отправить имя пользователя, продолжаем..." << std::endl;
    }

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
            result = _snprintf(txbuf, size, "info|");
            send_result = send(ConnectSocket, txbuf, result, 0);
            if (send_result == SOCKET_ERROR) {
                std::cout << "[!] Не удалось отправить запрос информации" << std::endl;
            }
            continue;
        }
        else if (message == "/reconnect") {
            {
                std::lock_guard<std::mutex> lock(io_mutex);
                std::cout << "[*] Попытка переподключения..." << std::endl;
            }
            
            // Закрываем старое соединение
            closesocket(ConnectSocket);
            
            // Создаем новое соединение
            ConnectSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (ConnectSocket != INVALID_SOCKET) {
                // Пытаемся подключиться снова
                if (connect(ConnectSocket, (sockaddr*)&ServerAddr, sizeof(ServerAddr)) != SOCKET_ERROR) {
                    std::cout << "[✓] Переподключение успешно!" << std::endl;
                    
                    // Отправляем имя пользователя снова
                    result = _snprintf(txbuf, size, "username|%s", username);
                    send(ConnectSocket, txbuf, result, 0);
                }
                else {
                    std::cout << "[!] Не удалось переподключиться" << std::endl;
                }
            }
            continue;
        }

        if (message.empty()) {
            continue;
        }

        result = _snprintf(txbuf, size, "message|%s", message.c_str());
        send_result = send(ConnectSocket, txbuf, result, 0);
        
        if (send_result == SOCKET_ERROR) {
            int error = WSAGetLastError();
            std::lock_guard<std::mutex> lock(io_mutex);
            
            if (error == WSAECONNRESET || error == WSAECONNABORTED) {
                std::cout << "[!] Соединение потеряно. Попробуйте /reconnect" << std::endl;
            }
            else {
                std::cout << "[!] Не удалось отправить сообщение (ошибка " << error << "). Попробуйте еще раз." << std::endl;
            }
            
            // НЕ завершаем программу, просто выводим сообщение
            continue;
        }
    }

    running = false;
    
    // Ждем завершения потока приема
    Sleep(100);
    
    closesocket(ConnectSocket);
    WSACleanup();
    
    delete[] rxbuf;
    delete[] txbuf;
    
    std::cout << "[*] Клиент завершает работу..." << std::endl;
    std::cout << "Нажмите Enter для выхода...";
    std::cin.get();
    return 0;
}

int main(int argc, char* argv[]) {
    std::cout << "=== Устойчивый чат-клиент (Windows) ===" << std::endl;
    std::cout << "Особенности:" << std::endl;
    std::cout << "  - Автоматическое восстановление при ошибках сети" << std::endl;
    std::cout << "  - Не отключается при временных проблемах" << std::endl;
    std::cout << "  - Команда /reconnect для ручного переподключения" << std::endl;
    std::cout << "======================================" << std::endl;
    
    return client();
}