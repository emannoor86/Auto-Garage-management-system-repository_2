#pragma once
#include <string>

// Domain model classes shared by the project modules.
// Keep these as data objects; validation and database operations belong in services/repositories.

class Customer {
public:
    long long id{};
    std::string fullName, phone, email, address;
};

class Vehicle {
public:
    long long id{}, customerId{};
    std::string make, model, vin, registrationNumber;
    int modelYear{};
};

class Employee {
public:
    long long id{};
    std::string fullName, phone, jobTitle;
};

class Mechanic : public Employee {
public:
    std::string specialization;
    bool active{true};
};

class Service {
public:
    long long id{}, vehicleId{}, mechanicId{};
    std::string serviceCode, description, status;
};

class Inventory {
public:
    long long id{};
    std::string partCode, partName;
    int quantity{}, reorderLevel{};
    double unitPrice{};
};

class Invoice {
public:
    long long id{}, serviceId{};
    double subtotal{}, discount{}, total{};
};

class Payment {
public:
    long long id{}, invoiceId{};
    double amount{};
    std::string method, status;
};
