#include "mbed.h"
using namespace std::chrono_literals;

DigitalOut health_led(LED1);
DigitalOut command_led(LED2);
DigitalOut scrub_led(LED3);
InterruptIn button(BUTTON1);

EventQueue periodic_queue;
EventQueue command_queue;                 // change 1: lowercase, matches command_isr
Thread periodic_thread(osPriorityLow);
Thread command_thread(osPriorityHigh);

CAN can_bus_1(PD_0, PD_1, 500000);          // have to match the bitrate of the MCP2515 500000 bit/s 
const unsigned ID = 0x100;                // placeholder ID

uint16_t fault_counter = 0;

void busy_wait(std::chrono::milliseconds duration) {
    Timer t;
    t.start();
    while (t.elapsed_time() < duration) { }
}

bool can_transmit(const uint8_t* packet, uint8_t len){
    CANMessage msg(ID, packet, len);
    return can_bus_1.write(msg);
}


void can_rx_handler(){
    CANMessage msg;
    while (can_bus_1.read(msg)){

        printf("RX id=0x%03X len=%d data:", (unsigned)msg.id, msg.len);
        for (int i = 0; i < msg.len; i++) {
            printf(" %02X", msg.data[i]);
        }
        printf("\r\n");
        
        if (msg.len == 8 && msg.data[0] == 0x7E && msg.data[7] == 0x7F) {
            command_led = 1;   
            busy_wait(50ms);
            command_led = 0;   
        }
        else{
            fault_counter ++;
        }
    }    
}

void rx_isr() { 
    command_queue.call(can_rx_handler);                     // start the handler
}    

void health_task() {
    health_led = 1;                       
    busy_wait(500ms);
    health_led = 0;
}

void scrub_task() {
    scrub_led = 1;
    busy_wait(1000ms);
    scrub_led = 0;
}


void send_test() {                       // runs in the command thread
    uint8_t pkt[8] = {0x7E, 0x01, 0x05, 0x10, 0x03, 0x2A, 0x94, 0x7F};
    can_transmit(pkt, 8);
}

void button_isr() {
    command_queue.call(send_test);       // button press -> send one packet
}



int main() {
    periodic_thread.start(callback(&periodic_queue, &EventQueue::dispatch_forever));
    command_thread.start(callback(&command_queue, &EventQueue::dispatch_forever));
    periodic_queue.call_every(4000ms, scrub_task);
    periodic_queue.call_every(6000ms, health_task);
    
    can_bus_1.mode(CAN::LocalTest);                     // internally wires CANTx to CANRx for loopback test
    button.rise(button_isr);
    can_bus_1.attach(rx_isr, CAN::RxIrq);
    
    
    
    
    while (true) {
        ThisThread::sleep_for(1s);
    }
}

