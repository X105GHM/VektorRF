library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.env.all;

entity tb_pulse is end;
architecture test of tb_pulse is
    signal clk, clear, valid, edge, level, trig : std_logic := '0';
    signal i,q : signed(15 downto 0);
    signal width : unsigned(31 downto 0);
    signal transitions : integer := 0;
begin
    clk <= not clk after 5 ns;
    dut: entity work.pulse_rx port map(clk,clear,valid,i,q,to_unsigned(10000,32),
        to_unsigned(5000,32),edge,level,trig,width);
    process(clk)
        constant expected : integer_vector := (23,58,174,174,58);
    begin
        if rising_edge(clk) and edge='1' then
            assert transitions<=4 severity failure;
            assert width=expected(transitions) severity failure;
            assert trig=not level severity failure;
            if transitions mod 2=0 then assert trig='1' severity failure;
            else assert trig='0' severity failure;
            end if;
            transitions <= transitions+1;
        end if;
    end process;
    process
        procedure send(x,y,n : integer) is
        begin
            i <= to_signed(x,16); q <= to_signed(y,16);
            for k in 1 to 16*n loop
                if k mod 29=0 then valid<='0'; wait until rising_edge(clk); end if;
                valid<='1'; wait until rising_edge(clk);
            end loop;
        end;
    begin
        clear<='1'; wait until rising_edge(clk); clear<='0';
        send(0,0,10); send(1000,0,3); send(0,0,7);
        send(60,80,40); send(80,0,18);
        send(0,0,174);
        send(-32768,-32768,174);
        send(0,0,58); send(0,-120,6);
        valid <= '0'; wait for 120 ns;
        assert transitions=5 severity failure;
        clear<='1'; wait until rising_edge(clk); clear<='0';
        send(0,0,10); wait for 100 ns;
        assert transitions=5 severity failure;
        report "PULSE TEST COMPLETE";
        finish;
    end process;
end architecture;
