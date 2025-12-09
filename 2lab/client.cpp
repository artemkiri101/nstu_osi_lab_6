#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <vector>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>

int main() {
    std::string serverAddress;
    unsigned short port;
    std::string input;
    
    // Ввод параметров подключения
    std::cout << "=== Клиент шифрования ===" << std::endl;
    std::cout << "Поддерживаемые адреса сервера:" << std::endl;
    std::cout << "- Локальная петля: localhost или 127.0.0.1" << std::endl;
    std::cout << "- Локальная сеть: например, 192.168.1.100" << std::endl;
    std::cout << "- Глобальная сеть: доменное имя или публичный IP" << std::endl;
    std::cout << "==================================" << std::endl;
    
    std::cout << "\nВведите адрес сервера: ";
    std::getline(std::cin, serverAddress);
    
    std::cout << "Введите порт сервера: ";
    std::cin >> port;
    std::cin.ignore(); // Очистка буфера
    
    // Проверка и разрешение доменного имени если нужно
    std::string resolvedIP = serverAddress;
    
    // Если введен не IP-адрес (содержит буквы или не цифры/точки)
    if (serverAddress.find_first_not_of("0123456789.") != std::string::npos) {
        if (serverAddress == "localhost") {
            resolvedIP = "127.0.0.1";
            std::cout << "[*] localhost преобразован в 127.0.0.1" << std::endl;
        } else {
            // Попытка разрешить доменное имя
            struct hostent *host = gethostbyname(serverAddress.c_str());
            if (host == NULL) {
                std::cerr << "[!] Не удалось разрешить доменное имя: " << serverAddress << std::endl;
                std::cout << "Попробуйте использовать IP-адрес напрямую" << std::endl;
                std::cout << "Press Enter to exit...";
                std::cin.get();
                return 1;
            }
            
            // Берем первый IP-адрес из списка
            struct in_addr **addr_list = (struct in_addr **)host->h_addr_list;
            resolvedIP = inet_ntoa(*addr_list[0]);
            std::cout << "[*] Доменное имя " << serverAddress << " преобразовано в IP: " << resolvedIP << std::endl;
        }
    }
    
    // Определение типа сети по IP-адресу
    std::string networkType = "Неизвестная сеть";
    if (resolvedIP == "127.0.0.1") {
        networkType = "Локальная петля";
    } else if (resolvedIP.substr(0, 8) == "192.168." ||
               resolvedIP.substr(0, 3) == "10." ||
               (resolvedIP.substr(0, 4) == "172." && 
                std::stoi(resolvedIP.substr(4, 3)) >= 16 &&
                std::stoi(resolvedIP.substr(4, 3)) <= 31)) {
        networkType = "Локальная сеть";
    } else {
        networkType = "Глобальная сеть";
    }
    
    std::cout << "[*] Тип сети: " << networkType << std::endl;
    std::cout << "[*] Подключение к " << resolvedIP << ":" << port << "..." << std::endl;

    // Создание сокета
    int clientSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (clientSocket < 0) {
        std::cerr << "[!] Ошибка создания сокета: " << strerror(errno) << std::endl;
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 1;
    }

    // Настройка таймаута соединения
    struct timeval timeout;
    timeout.tv_sec = 10;  // 10 секунд таймаут
    timeout.tv_usec = 0;
    
    setsockopt(clientSocket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(clientSocket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    // Настройка адреса сервера
    sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);

    // Преобразование строки с IP в бинарный формат
    if (inet_pton(AF_INET, resolvedIP.c_str(), &serverAddr.sin_addr) != 1) {
        std::cerr << "[!] Неверный адрес сервера: " << strerror(errno) << std::endl;
        close(clientSocket);
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 1;
    }

    // Подключение к серверу
    std::cout << "[*] Установка соединения..." << std::endl;
    if (connect(clientSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
        std::cerr << "[!] Ошибка подключения: " << strerror(errno) << std::endl;
        
        // Детализация ошибки
        if (errno == ECONNREFUSED) {
            std::cout << "  - Сервер не отвечает на порту " << port << std::endl;
            std::cout << "  - Убедитесь, что сервер запущен" << std::endl;
        } else if (errno == ETIMEDOUT) {
            std::cout << "  - Таймаут соединения" << std::endl;
            std::cout << "  - Проверьте доступность сети" << std::endl;
        } else if (errno == ENETUNREACH) {
            std::cout << "  - Сеть недоступна" << std::endl;
            std::cout << "  - Проверьте подключение к сети" << std::endl;
        }
        
        close(clientSocket);
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 1;
    }

    std::cout << "[✓] Успешно подключено к серверу!" << std::endl;
    std::cout << "[*] Адрес сервера: " << resolvedIP << ":" << port << std::endl;
    std::cout << "[*] Тип соединения: " << networkType << std::endl;

    // Ввод данных от пользователя
    std::cout << "\nВведите текст для шифрования (только латинские буквы): ";
    std::getline(std::cin, input);

    // Проверка ввода
    if (input.empty()) {
        std::cout << "[!] Введена пустая строка" << std::endl;
        close(clientSocket);
        std::cout << "Press Enter to exit...";
        std::cin.get();
        return 0;
    }

    // Отправка данных серверу
    ssize_t sendResult = send(clientSocket, input.c_str(), input.size(), 0);
    if (sendResult < 0) {
        std::cerr << "[!] Ошибка отправки: " << strerror(errno) << std::endl;
    }
    else {
        std::cout << "[→] Данные отправлены серверу (" << sendResult << " байт)" << std::endl;
    }

    // Получение ответа от сервера
    char buffer[1024];
    ssize_t bytesReceived = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);

    if (bytesReceived > 0) {
        buffer[bytesReceived] = '\0'; // Добавляем нуль-терминатор
        std::string response(buffer);
        std::cout << "\n[←] Ответ от сервера (" << bytesReceived << " байт):" << std::endl;
        std::cout << "Зашифрованный текст: " << response << std::endl;
        
        // Дополнительная информация
        std::cout << "\n=== Информация о соединении ===" << std::endl;
        std::cout << "Сервер: " << resolvedIP << ":" << port << std::endl;
        std::cout << "Тип сети: " << networkType << std::endl;
        std::cout << "Отправлено: " << input.size() << " байт" << std::endl;
        std::cout << "Получено: " << bytesReceived << " байт" << std::endl;
        std::cout << "================================" << std::endl;
    }
    else if (bytesReceived == 0) {
        std::cout << "[!] Сервер закрыл соединение" << std::endl;
    }
    else {
        std::cerr << "[!] Ошибка приема: " << strerror(errno) << std::endl;
    }

    // Закрытие соединения
    close(clientSocket);

    std::cout << "\n[!] Клиент завершает работу" << std::endl;
    std::cout << "Press Enter to exit...";
    std::cin.get();
    return 0;
}