library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- RX only. symbol_start marks the first of 22 accepted samples (2 per chip).
-- A discontinuity must assert clear before the next symbol.
entity dsss_demod is
    port (
        clk, clear, valid, symbol_start : in std_logic;
        i_in, q_in : in signed(15 downto 0);
        bit_valid, bit_out : out std_logic
    );
end entity;

architecture rtl of dsss_demod is
    constant barker : std_logic_vector(0 to 10) := "10110111000";
    subtype sample is signed(20 downto 0);
    signal acc_i, acc_q, prev_i, prev_q : sample;
    signal count : natural range 0 to 21;
    signal locked, pending : std_logic;
    signal mul_i, mul_q : signed(41 downto 0);
begin
    process(clk)
        variable vi, vq : sample;
        variable dot : signed(42 downto 0);
    begin
        if rising_edge(clk) then
            bit_valid <= '0';
            pending <= '0';
            if clear='1' then
                count <= 0;
                locked <= '0';
                bit_out <= '0';
            else
                if pending='1' then
                    dot := resize(mul_i,43)+resize(mul_q,43);
                    bit_valid <= '1';
                    bit_out <= dot(dot'high);
                end if;
                if valid='1' then
                    vi := resize(i_in,21);
                    vq := resize(q_in,21);
                    if symbol_start='1' then
                        if count/=0 then locked <= '0'; end if;
                        acc_i <= vi;
                        acc_q <= vq;
                        count <= 1;
                    elsif count=0 then
                        locked <= '0';
                    else
                        if barker(count/2)='0' then
                            vi := -vi;
                            vq := -vq;
                        end if;
                        vi := vi+acc_i;
                        vq := vq+acc_q;
                        if count=21 then
                            if locked='1' then
                                mul_i <= vi*prev_i;
                                mul_q <= vq*prev_q;
                                pending <= '1';
                            end if;
                            locked <= '1';
                            prev_i <= vi;
                            prev_q <= vq;
                            count <= 0;
                        else
                            acc_i <= vi;
                            acc_q <= vq;
                            count <= count+1;
                        end if;
                    end if;
                end if;
            end if;
        end if;
    end process;
end architecture;
