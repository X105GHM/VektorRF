library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.env.all;

entity tb_dsss is end;
architecture test of tb_dsss is
    signal clk, clear, valid, first, ready, decision : std_logic := '0';
    signal i, q : signed(15 downto 0);
begin
    clk <= not clk after 5 ns;
    dut: entity work.dsss_demod port map(clk,clear,valid,first,i,q,ready,decision);
    process
        variable seed : unsigned(31 downto 0) := x"92fcd08a";
        variable a, b : integer;
        variable xi, xq, last_i, last_q : signed(20 downto 0);
        variable product : signed(42 downto 0);
        variable expected_bit : std_logic;
        constant polarity : integer_vector(0 to 10) := (1,-1,1,1,-1,1,1,1,-1,-1,-1);
        procedure tick is
        begin
            wait until rising_edge(clk);
            wait for 1 ns;
        end;
        procedure symbol(x,y : integer; expected : std_logic) is
            constant chips : string := "+-++-+++---";
            variable sign : integer;
        begin
            for k in 0 to 21 loop
                if k=7 then
                    valid <= '0';
                    tick;
                    assert ready='0' severity failure;
                end if;
                valid <= '1';
                if k=0 then first <= '1'; else first <= '0'; end if;
                if chips(1+k/2)='+' then sign := 1; else sign := -1; end if;
                i <= to_signed(x*sign,16);
                q <= to_signed(y*sign,16);
                tick;
                assert ready='0' severity failure;
            end loop;
            valid <= '0';
            tick;
            if expected='X' then
                assert ready='0' severity failure;
            else
                assert ready='1' and decision=expected severity failure;
            end if;
        end;
    begin
        clear <= '1';
        tick;
        clear <= '0';
        symbol(32767,32767,'X');
        symbol(-32767,-32767,'1');
        symbol(-21000,-29000,'0');
        symbol(-500,30000,'1');
        clear <= '1';
        tick;
        clear <= '0';
        symbol(5,0,'X');
        symbol(9,0,'0');
        first <= '1';
        valid <= '1';
        tick;
        symbol(20,0,'X');
        symbol(-20,0,'1');
        -- Bit-exact reference for back-to-back symbols with arbitrary IQ.
        clear <= '1';
        tick;
        clear <= '0';
        valid <= '1';
        for n in 0 to 127 loop
            xi := (others=>'0');
            xq := (others=>'0');
            for k in 0 to 21 loop
                seed := seed(30 downto 0) & (seed(31) xor seed(21) xor seed(1) xor seed(0));
                a := to_integer(signed(seed(15 downto 0)));
                b := to_integer(signed(seed(31 downto 16)));
                i <= to_signed(a,16);
                q <= to_signed(b,16);
                xi := xi+a*polarity(k/2);
                xq := xq+b*polarity(k/2);
                if k=0 then first <= '1'; else first <= '0'; end if;
                tick;
                if k=0 and n>=2 then
                    assert ready='1' and decision=expected_bit severity failure;
                else
                    assert ready='0' severity failure;
                end if;
            end loop;
            if n>0 then
                product := resize(xi*last_i,43)+resize(xq*last_q,43);
                expected_bit := product(42);
            end if;
            last_i := xi;
            last_q := xq;
        end loop;
        valid <= '0';
        tick;
        assert ready='1' and decision=expected_bit severity failure;
        report "DSSS TEST COMPLETE";
        finish;
    end process;
end architecture;
