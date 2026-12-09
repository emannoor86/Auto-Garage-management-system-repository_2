# Auto Garage Management System — Eman's implementation

This is a cross-laptop **web application starter implementation** for Eman's assigned scope:
- MySQL relational database and core entities
- C++ OOP backend and data-access layer
- Login, password hashing, server-side sessions and inactivity timeout
- Role-based access control (RBAC)
- Customer and vehicle CRUD/search foundation
- Responsive browser frontend

The SRS defines FR-15 login/authentication, FR-16 role assignment and FR-17 role-based restrictions. The development plan assigns Eman the database, data access, login, password security, session timeout and RBAC responsibilities.

## Important deployment model
The OOP domain model declarations are in `backend/models/Models.h`; the `Database` class in `backend/main.cpp` is the initial data-access layer.

The application runs on **one central server**, not separately on every laptop. Users open the same URL in Chrome/Firefox. MySQL is private to the server and is not exposed to the public internet.

This project uses Docker Compose for reproducible deployment. It is suitable for a Linux server (Ubuntu recommended). Teammates' laptops only need a web browser.

## Requirements
- Docker Engine + Docker Compose plugin on the server
- A Linux server/VPS for internet access, or a computer on the garage LAN for local-network access
- A domain name and HTTPS reverse proxy (recommended before real use)

## Run on a server
1. Copy this folder to the server.
2. In the project folder, create `.env` from `.env.example`:
   ```bash
   cp .env.example .env
   ```
3. Edit `.env`. Set strong unique values for `MYSQL_ROOT_PASSWORD`, `MYSQL_PASSWORD`, `APP_SESSION_SECRET`. Do not commit `.env` to GitHub.
4. Start:
   ```bash
   docker compose up --build -d
   ```
5. Open `http://SERVER-IP:8080` from a laptop on the same network.
6. For internet access, point a domain to the server and put HTTPS (Caddy/Nginx) in front of port 8080. Do not expose MySQL port 3306 publicly.

## First administrator
On first start, the backend creates an initial owner account only when `BOOTSTRAP_ADMIN=true`.
- Username: `owner`
- Password: value of `BOOTSTRAP_ADMIN_PASSWORD` in `.env`
- Change this password immediately after first login (password change UI/API is a production follow-up; until then use a strong unique bootstrap password and disable bootstrap after account creation).

Set `BOOTSTRAP_ADMIN=false` after the initial account has been created, then restart the app.

## API
All API routes are under `/api`.
- `POST /api/login` JSON `{ "username": "...", "password": "..." }`
- `POST /api/logout`
- `POST /api/users` (garage_owner only; creates a user and assigns one of the five roles)
- `GET /api/me`
- `GET /api/customers` (authorized users)
- `POST /api/customers` (owner, service_manager)
- `PUT /api/customers/{id}` (owner, service_manager)
- `GET /api/vehicles` (authorized users)
- `POST /api/vehicles` (owner, service_manager)
- `GET /api/health`

Login sets an HttpOnly session cookie. The backend stores only a SHA-256 hash of the random session token. Session inactivity timeout defaults to 20 minutes (`SESSION_TIMEOUT_MINUTES`).

## Roles
- `garage_owner`
- `service_manager`
- `technician`
- `inventory_staff`
- `accountant`

The server checks permissions on every protected API request. Hiding a button in HTML is not security; the backend authorization check is the security boundary. Technicians are explicitly denied financial summary access. The initial implementation does not expose financial endpoints.

## Database
`database/schema.sql` creates the core relational tables:
users, sessions, customers, vehicles, mechanics, services, inventory_parts, invoices and payments.
The other team members should use these same table names/foreign keys when integrating their modules. Add their module-specific columns/tables through reviewed migrations rather than independently creating duplicate databases.

## Integration contract for teammates
- Aqsa: use `customers` and `vehicles`; services reference `vehicles.id` and `mechanics.id`.
- Bisma: use `inventory_parts`, `services`, `invoices`, `payments`. Enforce service completion before invoice creation in the backend.
- Noor: add attendance/payroll tables referencing `users.id` or an employee table; don't store payroll in the browser.
- All modules: call the same backend API and share the same MySQL database. Never connect a browser directly to MySQL.

## Development notes / limitations
This is a functional foundation for Eman's assigned modules, not a claim that the whole team's 26 acceptance tests are complete. Customer/vehicle management is a starter CRUD API. Service workflow, inventory operations, billing, payroll, reporting, password reset/change, audit logging, automated backups and full acceptance tests must be completed with the respective teammates before final submission.

For production:
- Serve only behind HTTPS.
- Set secure cookies (`COOKIE_SECURE=true`) when HTTPS is enabled.
- Restrict server firewall to HTTP/HTTPS; keep database private.
- Use a managed database or encrypted automated backups.
- Rotate secrets and remove bootstrap credentials.
- Add rate limiting, audit logs, CSRF protection if cookie-authenticated state-changing requests are exposed cross-origin, and password-change/reset flows.
