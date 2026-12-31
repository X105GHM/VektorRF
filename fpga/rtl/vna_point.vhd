-- Offline single-point VNA prototype. No pin mapping or radio connection.
-- All control inputs are synchronous to clk. A physical interlock must also
-- suppress RF independently of the clock, FPGA image, host and USB.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vna_point is
    generic (samples : positive := 1024; timeout_ticks : positive := 100000);
    port (
        clk, rst, sample_ce : in std_logic;
        vna_mode, permit, link_ok, arm, kick, overrange : in std_logic;
        level : in unsigned(15 downto 0);
        ref_i, ref_q, dut_i, dut_q : in signed(15 downto 0);
        tx_gate, done, fault : out std_logic;
        tx_i, tx_q : out signed(15 downto 0);
        a_re, a_im, b_re, b_im : out signed(39 downto 0)
    );
end entity;

architecture rtl of vna_point is
    signal running, allowed, prev_arm, prev_kick : std_logic := '0';
    signal amp : signed(15 downto 0) := (others=>'0');
    signal position : natural range 0 to samples-1 := 0;
    signal budget : natural range 0 to timeout_ticks := 0;
    signal elapsed : natural range 0 to 4*samples := 0;
    subtype acc is signed(39 downto 0);
    function mix(i,q : signed(15 downto 0); phase : natural) return acc is
    begin
        case phase mod 4 is
            when 0 => return resize(i,40);
            when 1 => return resize(q,40);
            when 2 => return -resize(i,40);
            when others => return -resize(q,40);
        end case;
    end function;
    function overload(x : signed(15 downto 0)) return boolean is
    begin return x >= 31000 or x <= -31000; end function;
begin
    assert samples mod 4=0 and samples<=65536 severity failure;
    allowed <= '1' when rst='0' and vna_mode='1' and permit='1' and link_ok='1' and overrange='0'
        and not (overload(ref_i) or overload(ref_q) or overload(dut_i) or overload(dut_q)) else '0';
    tx_gate <= running and allowed;
    -- One coherent quarter-rate probe. Level is digital amplitude only.
    tx_i <= amp when tx_gate='1' and position mod 4=0 else
            -amp when tx_gate='1' and position mod 4=2 else (others=>'0');
    tx_q <= amp when tx_gate='1' and position mod 4=1 else
            -amp when tx_gate='1' and position mod 4=3 else (others=>'0');
    process(clk) begin
        if rising_edge(clk) then
            done<='0'; prev_arm<=arm; prev_kick<=kick;
            if rst='1' then
                prev_arm<='1'; prev_kick<='1';
                running<='0'; fault<='0'; budget<=0; elapsed<=0; position<=0;
                a_re<=(others=>'0'); a_im<=(others=>'0'); b_re<=(others=>'0'); b_im<=(others=>'0');
            elsif running='0' then
                if arm='1' and prev_arm='0' then
                    if allowed='1' and kick='1' and prev_kick='0' and level>0 and level<=1024 then
                        amp<=signed(level); running<='1'; fault<='0';
                        position<=0; budget<=timeout_ticks; elapsed<=0;
                        a_re<=(others=>'0'); a_im<=(others=>'0'); b_re<=(others=>'0'); b_im<=(others=>'0');
                    else fault<='1';
                    end if;
                end if;
            elsif allowed/='1' or budget<=1 or elapsed>=4*samples-1 then
                running<='0'; fault<='1';
            else
                elapsed<=elapsed+1;
                if kick='1' and prev_kick='0' then budget<=timeout_ticks;
                else budget<=budget-1;
                end if;
                if sample_ce='1' then
                    a_re<=a_re+mix(ref_i,ref_q,position);
                    a_im<=a_im+mix(ref_i,ref_q,position+1);
                    b_re<=b_re+mix(dut_i,dut_q,position);
                    b_im<=b_im+mix(dut_i,dut_q,position+1);
                    if position=samples-1 then running<='0'; done<='1';
                    else position<=position+1;
                    end if;
                end if;
            end if;
        end if;
    end process;
end architecture;
