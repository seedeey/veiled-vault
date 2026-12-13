require("@nomicfoundation/hardhat-ethers");
try{require("@fhevm/hardhat-plugin");}catch(e){}
module.exports={solidity:{version:"0.8.24",settings:{optimizer:{enabled:true,runs:200}}},networks:{sepolia:{url:process.env.SEPOLIA_RPC_URL||"https://ethereum-sepolia-rpc.publicnode.com",accounts:process.env.PRIVATE_KEY?[process.env.PRIVATE_KEY]:[]}}};
