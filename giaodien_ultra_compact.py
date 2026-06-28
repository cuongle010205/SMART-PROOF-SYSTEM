import customtkinter as ctk
import serial
import serial.tools.list_ports
import threading
import datetime
import time
from tkinter import messagebox

ctk.set_appearance_mode("dark")
ctk.set_default_color_theme("blue")


class SmartRoofApp:

    def __init__(self, root):

        self.root = root
        self.root.title("SMART ROOF SYSTEM")
        self.root.geometry("850x550")
        self.root.minsize(800, 500)

        self.ser = None
        self.is_receiving = False

        self.temp_threshold_var = ctk.StringVar(value="32 °C")
        self.hum_threshold_var = ctk.StringVar(value="85 %")
        self.light_threshold_var = ctk.StringVar(value="70 %")

        self.create_ui()

    # ==========================
    # CARD
    # ==========================

    def create_card(self, parent, title, value, row, col):

        frame = ctk.CTkFrame(
            parent,
            corner_radius=20,
            height=85
        )

        frame.grid(
            row=row,
            column=col,
            padx=6,
            pady=6,
            sticky="nsew"
        )

        title_lbl = ctk.CTkLabel(
            frame,
            text=title,
            font=("Segoe UI", 11, "bold")
        )

        title_lbl.pack(pady=(20, 10))

        value_lbl = ctk.CTkLabel(
            frame,
            text=value,
            font=("Segoe UI", 18, "bold")
        )

        value_lbl.pack()

        return value_lbl

    # ==========================
    # UI
    # ==========================

    def create_ui(self):

        # HEADER
        header = ctk.CTkFrame(
            self.root,
            corner_radius=15
        )

        header.pack(
            fill="x",
            padx=6,
            pady=6
        )

        ctk.CTkLabel(
            header,
            text="🏠 SMART ROOF SYSTEM",
            font=("Segoe UI", 30, "bold")
        ).pack(
            side="left",
            padx=20,
            pady=6
        )

        right = ctk.CTkFrame(
            header,
            fg_color="transparent"
        )

        right.pack(
            side="right",
            padx=20
        )

        self.status_label = ctk.CTkLabel(
            right,
            text="🔴 OFFLINE",
            font=("Segoe UI", 12, "bold")
        )

        self.status_label.pack(
            side="left",
            padx=4
        )

        self.connect_btn = ctk.CTkButton(
            right,
            text="CONNECT",
            width=120,
            command=self.toggle_connection
        )

        self.connect_btn.pack(side="left")

        # COM BAR

        top_bar = ctk.CTkFrame(self.root)
        top_bar.pack(fill="x", padx=6)

        ctk.CTkLabel(
            top_bar,
            text="COM Port:"
        ).pack(
            side="left",
            padx=4
        )

        self.combox = ctk.CTkComboBox(
            top_bar,
            values=self.get_ports(),
            width=150
        )

        self.combox.pack(
            side="left",
            padx=4
        )

        if self.get_ports():
            self.combox.set(self.get_ports()[0])

        self.sync_btn = ctk.CTkButton(
            top_bar,
            text="🕒 SYNC TIME",
            command=self.sync_time
        )

        self.sync_btn.pack(
            side="right",
            padx=4
        )

        # SENSOR AREA

        sensor_frame = ctk.CTkFrame(self.root)

        sensor_frame.pack(
            fill="x",
            padx=6,
            pady=4
        )

        for i in range(3):
            sensor_frame.grid_columnconfigure(
                i,
                weight=1
            )

        self.temp_card = self.create_card(
            sensor_frame,
            "🌡 TEMPERATURE",
            "-- °C",
            0,
            0
        )

        self.humi_card = self.create_card(
            sensor_frame,
            "💧 HUMIDITY",
            "-- %",
            0,
            1
        )

        self.light_card = self.create_card(
            sensor_frame,
            "☀ LIGHT",
            "-- %",
            0,
            2
        )

        self.rain_card = self.create_card(
            sensor_frame,
            "🌧 RAIN",
            "--",
            1,
            0
        )

        self.mode_card = self.create_card(
            sensor_frame,
            "⚙ MODE",
            "--",
            1,
            1
        )

        self.time_card = self.create_card(
            sensor_frame,
            "🕒 MCU TIME",
            "--:--",
            1,
            2
        )


        # THRESHOLD SETTINGS

        threshold_frame = ctk.CTkFrame(self.root)
        threshold_frame.pack(fill="x", padx=6, pady=4)

        ctk.CTkLabel(
            threshold_frame,
            text="THRESHOLD SETTINGS",
            font=("Segoe UI", 12, "bold")
        ).pack(pady=4)

        value_frame = ctk.CTkFrame(threshold_frame, fg_color="transparent")
        value_frame.pack(pady=5)

        for idx, (title, var) in enumerate([
            ("🌡 TEMP", self.temp_threshold_var),
            ("💧 HUM", self.hum_threshold_var),
            ("☀ LIGHT", self.light_threshold_var)
        ]):
            box = ctk.CTkFrame(value_frame)
            box.grid(row=0, column=idx, padx=6)

            ctk.CTkLabel(
                box,
                text=title,
                font=("Segoe UI", 12, "bold")
            ).pack(pady=(10, 5))

            ctk.CTkLabel(
                box,
                textvariable=var,
                font=("Segoe UI", 30, "bold")
            ).pack(pady=(0, 10))

        btn_frame = ctk.CTkFrame(threshold_frame, fg_color="transparent")
        btn_frame.pack(pady=4)

        ctk.CTkButton(
            btn_frame,
            text="▲ UP",
            width=150,
            command=lambda: self.send_command("U")
        ).grid(row=0, column=0, padx=4)

        ctk.CTkButton(
            btn_frame,
            text="▼ DOWN",
            width=150,
            command=lambda: self.send_command("D")
        ).grid(row=0, column=1, padx=4)

        ctk.CTkButton(
            btn_frame,
            text="NEXT",
            width=150,
            command=lambda: self.send_command("N")
        ).grid(row=0, column=2, padx=4)


        # CONTROL PANEL

        control = ctk.CTkFrame(self.root)

        control.pack(
            fill="both",
            expand=True,
            padx=6,
            pady=4
        )

        ctk.CTkLabel(
            control,
            text="CONTROL PANEL",
            font=("Segoe UI", 12, "bold")
        ).pack(pady=6)

        grid = ctk.CTkFrame(
            control,
            fg_color="transparent"
        )

        grid.pack()

        buttons = [
            ("START", "S"),
            ("STOP", "X"),
            ("RESET", "R"),
            ("MODE", "M"),
            ("MENU", "E"),
            ("NEXT", "N"),
            ("▲ UP", "U"),
            ("▼ DOWN", "D"),
            ("OPEN", "O"),
            ("CLOSE", "C")
        ]

        row = 0
        col = 0

        for text, cmd in buttons:

            btn = ctk.CTkButton(
                grid,
                text=text,
                width=110,
                height=35,
                font=("Segoe UI", 13, "bold"),
                command=lambda c=cmd: self.send_command(c)
            )

            btn.grid(
                row=row,
                column=col,
                padx=4,
                pady=4
            )

            col += 1

            if col == 3:
                col = 0
                row += 1

    # ==========================
    # COM PORT
    # ==========================

    def get_ports(self):

        ports = serial.tools.list_ports.comports()

        return [p.device for p in ports]

    # ==========================
    # CONNECT
    # ==========================

    def toggle_connection(self):

        if self.ser is None or not self.ser.is_open:

            try:

                port = self.combox.get()

                self.ser = serial.Serial(
                    port,
                    9600,
                    timeout=1
                )

                self.status_label.configure(
                    text=f"🟢 {port}"
                )

                self.connect_btn.configure(
                    text="DISCONNECT"
                )

                self.is_receiving = True

                threading.Thread(
                    target=self.receive_data,
                    daemon=True
                ).start()

            except Exception as e:

                messagebox.showerror(
                    "Error",
                    str(e)
                )

        else:

            self.is_receiving = False

            self.ser.close()

            self.status_label.configure(
                text="🔴 OFFLINE"
            )

            self.connect_btn.configure(
                text="CONNECT"
            )

    # ==========================
    # UART RECEIVE
    # ==========================

    def receive_data(self):

        while self.is_receiving:

            try:

                if self.ser.in_waiting:

                    line = self.ser.readline() \
                        .decode("utf-8") \
                        .strip()

                    data = line.split("|")

                    if len(data) >= 9:

                        self.root.after(
                            0,
                            self.update_gui,
                            data
                        )

            except:
                pass

            time.sleep(0.05)

    # ==========================
    # UPDATE GUI
    # ==========================

    def update_gui(self, data):

        self.temp_card.configure(
            text=f"{data[0]} °C"
        )

        self.humi_card.configure(
            text=f"{data[1]} %"
        )

        self.light_card.configure(
            text=f"{data[2]} %"
        )

        self.mode_card.configure(
            text=data[3]
        )

        self.time_card.configure(
            text=data[4]
        )

        if data[5].strip() == "1":

            self.rain_card.configure(
                text="RAINING",
                text_color="red"
            )

        else:

            self.rain_card.configure(
                text="NO RAIN",
                text_color="lime"
            )

        if len(data) >= 9:
            self.temp_threshold_var.set(f"{data[6]} °C")
            self.hum_threshold_var.set(f"{data[7]} %")
            self.light_threshold_var.set(f"{data[8]} %")

    # ==========================
    # SEND COMMAND
    # ==========================

    def send_command(self, cmd):

        if self.ser and self.ser.is_open:

            try:

                self.ser.write(
                    cmd.encode()
                )

            except Exception as e:

                messagebox.showerror(
                    "Error",
                    str(e)
                )

        else:

            messagebox.showwarning(
                "Warning",
                "Connect COM first"
            )

    # ==========================
    # SYNC TIME
    # ==========================

    def sync_time(self):

        if self.ser and self.ser.is_open:

            now = datetime.datetime.now()

            msg = now.strftime(
                "#%H%M%S"
            )

            self.ser.write(
                msg.encode()
            )

            messagebox.showinfo(
                "Sync",
                f"Time synced: {now.strftime('%H:%M:%S')}"
            )

        else:

            messagebox.showwarning(
                "Warning",
                "Connect COM first"
            )


if __name__ == "__main__":

    root = ctk.CTk()

    app = SmartRoofApp(root)

    root.mainloop()